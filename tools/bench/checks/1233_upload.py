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
HOTSPOT = 60   # A search of at most 15 seconds, and then 35 for each known network in range, of which there is at most one
NAME = "Mika-upload"


def upload(board):
    """What Bench.cpp says about the upload page: state, hotspot, address, pin, network, password, files, idle"""
    return fields(board.command("upload"))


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


def own_network(board, leave=swipe_back):
    before = board.memory()
    board.follow_events()
    open_screen(board)
    board.wait_event("wifi disconnected hotspot", HOTSPOT)
    board.watch(1)
    now = upload(board)
    board.expect(now["hotspot"] == 1 and now["address"] == "http://192.168.4.1" and now["network"] == NAME, f"It is {now}")
    board.expect(len(str(now["password"])) == 9, "The password does not have 9 characters")
    during = board.memory()
    board.note(f"Free internal memory: {before['internal']} before, {during['internal']} with the hotspot, "
               f"{during['lowest']} at the lowest")
    board.shot("hotspot")
    wait_for(board, lambda: in_the_air(board), 90, "This laptop does not see the hotspot")
    board.expect("WPA2" in in_the_air(board), "The hotspot has no WPA2")

    board.follow_events()
    leave(board)
    board.wait_event("wifi disconnected", 10)
    board.watch(1)
    board.expect(upload(board)["state"] == "off", "Uploads stayed on")


@check("Without Wi-Fi it makes a WPA2 hotspot, which ends with the screen", fresh=True,
       must_fail=lambda board: own_network(board, leave=lambda board: board.watch(1)))
def no_wifi(board):
    own_network(board)
    own_network(board, leave=press_button)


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


def ask(address, pin, request, body):
    connection = http.client.HTTPConnection(address.removeprefix("http://"), timeout=60)
    try:
        connection.request("POST", f"/api/{request}", body, {"X-Pin": f"{pin:06d}"})
        answer = connection.getresponse()
        return answer.status, answer.read().decode()
    finally:
        connection.close()


def over_wifi(board, right_pin=True):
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

        pin = now["pin"] if right_pin else (now["pin"] + 1) % 1000000
        status, text = ask(now["address"], pin, "mkdir", "/\nbench\n")
        board.expect(status == 200, f"No folder: {text}")
        name, contents, answers = f"upload-{int(time.time())}.wav", song(60), []
        sending = threading.Thread(target=lambda: answers.append(
            ask(now["address"], pin, "upload", f"/bench\n{name}\n".encode() + contents)))
        board.follow_events()
        started = time.monotonic()
        sending.start()
        board.watch(3)
        board.shot("uploading")
        sending.join(180)
        took = time.monotonic() - started
        board.expect(answers and answers[0][0] == 200, f"The upload failed: {answers}")
        board.note(f"{len(contents) / 1e6:.1f} MB in {took:.0f} s, with a screenshot meanwhile")
        board.watch(1)
        board.expect(upload(board)["files"] == 1, "The screen does not count the file")
        board.watch(6)
        board.expect(not board.take_events("screen (dimmed|off)"), "The screen dimmed")
        status, text = ask(now["address"], pin, "delete", f"/bench/{name}\n")
        board.expect(status == 200, f"The file is still on the card: {text}")

        swipe_back(board)
        board.watch(1)
        board.expect(upload(board)["state"] == "off", "Uploads stayed on")
        board.expect(not board.take_events("wifi .*"), "Leaving the screen changed the Wi-Fi")


@check("A song arrives over Wi-Fi with its progress on the screen, which stays awake", fresh=True,
       must_fail=lambda board: over_wifi(board, right_pin=False))
def wifi(board):
    over_wifi(board)
