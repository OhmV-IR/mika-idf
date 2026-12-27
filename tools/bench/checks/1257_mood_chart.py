from runner import check

NOON = 1830427200  # 2028-01-02T12:00:00Z, a Sunday. Without a time zone, local time is UTC


def clears(board, answer="MainButton"):
    board.follow_events()
    board.command(f"clock set {NOON}")
    board.wait_event("clock_change jumped=1 .*", 5)
    board.show("MoodPickerScreen")
    board.watch(0.5)
    board.tap("HappyFace")
    board.watch(4)
    board.expect(board.open()["screen"] == "MoodChartScreen", "The chart did not open after the reaction")
    board.where("MoodFace7")
    board.shot("mood-chart")
    board.expect(b"day 2028-01-02 happy\n" in board.read_flash("storage"), "The mood did not get into flash, so this check proves nothing")

    board.show("MessagesSettingsScreen")
    board.watch(0.5)
    board.tap("ClearMoodsRow")
    board.watch(1)
    board.expect(board.open()["message"] == "MessageDialog", "Clear moods did not ask for confirmation")
    board.tap(answer)
    board.watch(3)  # Until it is in flash
    board.restart()
    board.watch(3)
    board.show("MoodChartScreen")
    board.watch(0.5)
    found, _ = board.device.request("where MoodFace7")  # Not with where(), because without a mood there is none
    board.expect(not found, "The mood is still in the chart after a restart")


@check("The chart shows today's mood, and Clear moods erases it for good", fresh=True,
       must_fail=lambda board: clears(board, "CancelButton"),
       try_later="Swipe through a few weeks of the chart: is it clear which way is earlier, and is today easy to tap?")
def cleared(board):
    clears(board)
