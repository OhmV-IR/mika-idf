import http.client
import io
import subprocess
import threading
import time
import wave

from device import CouldNotRun, fields
from hotspot import Hotspot
from runner import check

NEEDS_HANDS = ["At home, open Upload in the app menu, scan the QR code with a phone, type the PIN and upload a song",
               "Where the board knows no Wi-Fi (or with the router off), do the same: the first QR code joins Mika-upload, and "
               "then open the address below it on the phone"]

JOINED = 60    # Seconds, see 1206_wifi.py
STILL = 10     # Without progress. The board gives up an upload after 30
HOTSPOT = 60   # A search of at most 15 seconds, and then 35 for each known network in range, of which there is at most one
NAME = "Mika-upload"
CHECK_STACK = 6144  # Bytes in one piece, for the task in WifiDriver.cpp that looks for internet once the hotspot has closed
ROUNDS = 5
# Bytes that may be gone after all rounds. One buffer of ESP-IDF's Wi-Fi is about 1600, and it may hold one more or less
# than before. So a round that forgets more than about 400 bytes is found
TOLERANCE = 2048


def upload(board):
    """What Upload_Page in Bench.cpp says: state, hotspot, address, pin, network, password, receiving, received, ..."""
    return fields(board.command("upload_page"))


def open_screen(board):
    board.show("NowPlayingScreen")
    board.press()
    board.watch(0.6)
    board.tap("UploadEntry")
    board.watch(0.6)
    board.expect(board.open()["screen"] == "UploadScreen", "The menu did not open UploadScreen")


def swipe_back(board):
    board.drag(60, 180, 300, 180, 200)


def press_button(board):
    board.press()


def wait_for(board, look, seconds, problem):
    end = time.monotonic() + seconds
    while not look():
        board.expect(time.monotonic() < end, problem)
        board.watch(0.5)


def in_the_air(board):
    """The security of the board's network as this laptop sees it, without joining it. None if it is not there"""
    # Windows only lists what it saw a while ago, and looks again when somebody asks. The language of its answer differs
    answer = subprocess.run(["netsh", "wlan", "show", "networks", "mode=bssid"], capture_output=True, text=True,
                            errors="replace")
    if answer.returncode != 0:
        raise CouldNotRun("Windows cannot list the networks: its Wi-Fi is off, or location access is")
    for part in answer.stdout.split("\n\n"):
        if NAME in part:
            return part
    return None


def join(board, router):
    board.follow_events()
    board.wifi("join", router.name, router.password)
    board.wait_event("wifi connected", JOINED)


def open_hotspot(board):
    board.follow_events()
    open_screen(board)
    board.wait_event("wifi disconnected hotspot", HOTSPOT)
    board.watch(1)


def close_hotspot(board, leave=swipe_back):
    board.follow_events()
    leave(board)
    board.wait_event("wifi disconnected", 10)
    board.watch(1)
    board.expect(upload(board)["state"] == "off", "Uploads stayed on")


def own_network(board, leave=swipe_back):
    before = board.memory()
    open_hotspot(board)
    now = upload(board)
    board.expect(now["hotspot"] == 1 and now["address"] == "http://192.168.4.1" and now["network"] == NAME, f"It is {now}")
    board.expect(len(str(now["password"])) == 9, "The password does not have 9 characters")
    during = board.memory()
    board.note(f"Free internal memory: {before['internal']} before, {during['internal']} with the hotspot, "
               f"{during['lowest']} at the lowest. The largest piece with the hotspot: {during['largest']}")
    board.expect(during["largest"] >= CHECK_STACK, f"With the hotspot, the largest piece is only {during['largest']} bytes")
    board.shot("hotspot")
    wait_for(board, lambda: in_the_air(board), 90, "This laptop does not see the hotspot")
    board.expect("WPA2" in in_the_air(board), "The hotspot has no WPA2")
    close_hotspot(board, leave)


@check("Without Wi-Fi it makes a WPA2 hotspot, which ends with the screen", fresh=True,
       must_fail=lambda board: own_network(board, leave=lambda board: board.watch(1)))
def no_wifi(board):
    own_network(board)
    own_network(board, leave=press_button)


def most_free(board):
    """Internal memory and PSRAM. The most of 15 seconds, because a search for networks and closing sockets hold some"""
    readings = []
    for _ in range(15):
        readings.append(board.memory())
        board.watch(1)
    return {kind: max(reading[kind] for reading in readings) for kind in ("internal", "psram")}


def again_and_again(board, leaks=False):
    open_hotspot(board)  # What only the first one makes, and then keeps, is no leak
    close_hotspot(board)
    before = most_free(board)
    if leaks:
        board.command("leak internal")
    for _ in range(ROUNDS):
        open_hotspot(board)
        close_hotspot(board)
    after = most_free(board)
    for kind, free in before.items():
        board.note(f"Free {kind} memory: {free} before {ROUNDS} hotspots, {after[kind]} after")
    for kind, free in before.items():
        board.expect(free - after[kind] <= TOLERANCE, f"{ROUNDS} hotspots took {free - after[kind]} bytes of {kind} memory")


@check(f"Opening and closing the hotspot {ROUNDS} times loses no memory", fresh=True,
       must_fail=lambda board: again_and_again(board, leaks=True))
def loses_nothing(board):
    again_and_again(board)


def back_to_normal(board, leaves=True):
    with Hotspot() as router:
        router.on()
        join(board, router)
        board.watch(5)  # Until it is in flash
        router.off()
        board.wait_event("wifi disconnected", 40)
        open_screen(board)
        board.wait_event("wifi disconnected hotspot", HOTSPOT)
        router.on()
        board.no_event("wifi connect.*", 10)  # The hotspot stays while it is used
        left = time.monotonic()
        if leaves:
            swipe_back(board)
        joined = board.wait_event("wifi connected", JOINED)
        board.note(f"On the saved network again {joined - left:.0f} s after leaving the screen")


@check("After the hotspot, it joins the saved network again by itself", fresh=True,
       must_fail=lambda board: back_to_normal(board, leaves=False))
def returns(board):
    back_to_normal(board)


def song(seconds):
    data = io.BytesIO()
    with wave.open(data, "wb") as file:
        file.setparams((2, 2, 44100, 0, "NONE", None))
        file.writeframes(bytes(4 * 44100 * seconds))
    return data.getvalue()


def ask(address, pin, request, body, stops=False):
    connection = http.client.HTTPConnection(address.removeprefix("http://"), timeout=60)
    try:
        body = body if isinstance(body, bytes) else body.encode()
        connection.request("POST", f"/api/{request}", pieces(body, stops),
                           {"X-Pin": f"{pin:06d}", "Content-Length": str(len(body))})
        answer = connection.getresponse()
        return answer.status, answer.read().decode()
    except (OSError, http.client.HTTPException) as error:
        return 0, str(error)
    finally:
        connection.close()


def pieces(data, stops):
    """Without the rest of the file if it stops"""
    for at in range(0, len(data), 16384):
        if stops and at > len(data) // 4:
            time.sleep(STILL + 10)
            return
        yield data[at:at + 16384]


def percent(now):
    return 100 * now["received"] // now["size"] if now["size"] else 0


def follow_progress(board):
    """Until the file has arrived. The screen gets the progress 4 times a second, so it may be behind what has
    arrived, but not by two looks, which are at least a second"""
    wait_for(board, lambda: upload(board)["receiving"], 20, "The file did not start to arrive")
    arrived, shown, moved = [0, 0], [], time.monotonic()
    while True:
        board.watch(0.5)
        now = upload(board)
        if not now["receiving"]:
            break
        shown.append(int(board.command("text Percent").removesuffix("%")))
        latest = percent(upload(board))
        board.expect(arrived[-2] <= shown[-1] <= latest,
                     f"The screen says {shown[-1]}%, but {arrived[-2]} to {latest}% have arrived")
        arrived.append(percent(now))
        if len(shown) == 3:
            board.shot("uploading")
        if len(shown) < 2 or shown[-1] != shown[-2]:
            moved = time.monotonic()
        board.expect(time.monotonic() - moved < STILL, f"The progress stands still at {shown[-1]}%")
    board.note(f"The screen said {', '.join(map(str, shown))}%")
    board.expect(len(set(shown)) >= 3, "The screen showed fewer than three steps of the progress")


def over_wifi(board, stops=False):
    board.set("dim_after", 5)
    with Hotspot() as router:
        router.on()
        join(board, router)
        open_screen(board)
        wait_for(board, lambda: upload(board)["address"], 10, "There is no address")
        now = upload(board)
        board.expect(now["state"] == "on" and now["hotspot"] == 0, f"It is {now}")
        board.shot("ready")
        page = http.client.HTTPConnection(now["address"].removeprefix("http://"), timeout=20)
        page.request("GET", "/")
        board.expect(b"<html" in page.getresponse().read().lower(), "The address does not give the upload page")
        page.close()

        pin = now["pin"]
        status, text = ask(now["address"], pin, "mkdir", "/\nbench\n")
        board.expect(status == 200, f"No folder: {text}")
        name, contents, answers = f"upload-{int(time.time())}.wav", song(60), []
        sending = threading.Thread(target=lambda: answers.append(
            ask(now["address"], pin, "upload", f"/bench\n{name}\n".encode() + contents, stops)), daemon=True)
        board.follow_events()
        started = time.monotonic()
        sending.start()
        follow_progress(board)
        sending.join(10)
        took = time.monotonic() - started
        board.expect(answers and answers[0][0] == 200, f"The upload failed: {answers}")
        board.note(f"{len(contents) / 1e6:.1f} MB in {took:.0f} s, with a screenshot meanwhile")
        added = board.command("text AddedCount")  # It stays for 3 seconds
        board.expect(added == "1 file added" and upload(board)["files"] == 1, f"The screen counts '{added}'")
        board.watch(6)
        board.expect(not board.take_events("screen (dimmed|off)"), "The screen dimmed")
        status, text = ask(now["address"], pin, "delete", f"/bench/{name}\n")
        board.expect(status == 200, f"The file is still on the card: {text}")

        swipe_back(board)
        board.watch(1)
        board.expect(upload(board)["state"] == "off", "Uploads stayed on")
        board.expect(not board.take_events("wifi .*"), "Leaving the screen changed the Wi-Fi")


@check("A song arrives over Wi-Fi with its progress on the screen, which stays awake", fresh=True,
       must_fail=lambda board: over_wifi(board, stops=True))
def wifi(board):
    over_wifi(board)
