"""main.reopen(): a new window while the program goes on (the lab starts every test like that), and the Effect builder's list,
which is refreshed once for the answers about all slots."""
from types import SimpleNamespace

import pytest

pytest.importorskip("PySide6")

from PySide6.QtWidgets import QMessageBox  # noqa: E402

from conftest import themed_app  # noqa: E402
from gp100mods.app import main as app_main, tab_view  # noqa: E402
from gp100mods.app.fx_library import DATA, KIND, LibraryWidget  # noqa: E402
from test_editor_gui import wait_for  # noqa: E402


@pytest.fixture(scope="module")
def qapp():
    return themed_app()


@pytest.fixture
def running(qapp, monkeypatch):
    """A window as run() leaves it: kept in main._window, with its error reporter."""
    monkeypatch.setattr(tab_view, "available", lambda: False)           # no web engine in this test
    window = app_main.MainWindow()
    window.reporter = SimpleNamespace(report_problem=window.report_problem)
    window.show()
    monkeypatch.setattr(app_main, "_window", window)
    yield window
    app_main._window.close()


@pytest.mark.parametrize("ends_with_the_last_window", [True, False])
def test_reopen_makes_a_new_window(qapp, running, ends_with_the_last_window):
    before = qapp.quitOnLastWindowClosed()
    qapp.setQuitOnLastWindowClosed(ends_with_the_last_window)
    running.settings.setValue("reopen/test", "old")
    seen = []

    def between():
        seen.append(app_main._window)
        running_settings = app_main.app_settings()
        running_settings.remove("reopen/test")

    reporter = running.reporter
    try:
        assert app_main.reopen(between)
        new = app_main._window
        assert seen == [None]                                           # no window while between() ran
        assert new is not running and new.isVisible() and new.reporter is reporter
        assert reporter.report_problem.__self__ is new                  # errors are reported by the new window
        assert new.settings.value("reopen/test") is None
        assert qapp.quitOnLastWindowClosed() == ends_with_the_last_window
        assert app_main.reopen() and app_main._window is not new        # and again, with nothing in between
    finally:
        qapp.setQuitOnLastWindowClosed(before)


def test_reopen_leaves_a_window_that_does_not_close(qapp, running, monkeypatch):
    monkeypatch.setattr(QMessageBox, "warning", staticmethod(lambda *a, **k: 0))
    between = []
    running.update_page.busy = True                                     # the pedal is being updated
    assert not app_main.reopen(lambda: between.append(1))
    assert app_main._window is running and running.isVisible() and not between
    running.update_page.busy = False
    monkeypatch.setattr(running, "_may_lose_edits", lambda: False)      # unsaved changes, and the player stays
    assert not app_main.reopen(lambda: between.append(1))
    assert app_main._window is running and running.isVisible() and not between
    monkeypatch.setattr(running, "_may_lose_edits", lambda: True)


def slot_text(library, slot):
    for g in range(library.topLevelItemCount()):
        group = library.topLevelItem(g)
        for i in range(group.childCount()):
            if group.child(i).data(0, KIND) == "slot" and group.child(i).data(0, DATA) == slot:
                return group.child(i).text(0)


def test_the_answers_for_all_slots_refresh_the_list_once(qapp, tmp_path, monkeypatch):
    library = LibraryWidget(tmp_path)
    library.set_pedal(True, {i: {"name": f"Effect {i}", "blocks": []} for i in range(16)})
    refreshed = []
    real = library.refresh
    monkeypatch.setattr(library, "refresh", lambda: (refreshed.append(1), real()))
    library.usage_came.timeout.disconnect()
    library.usage_came.timeout.connect(library.refresh)
    for slot in range(16):
        library.set_usage(slot, [slot, slot + 1])
    assert not refreshed                                                # not yet: more answers may come
    assert wait_for(lambda: refreshed, qapp)
    wait_for(lambda: False, qapp, 300)
    assert len(refreshed) == 1
    assert "in 1, 2" in slot_text(library, 0) and "in 16, 17" in slot_text(library, 15)
    library.set_usage(0, [])                                            # a later answer refreshes again
    assert wait_for(lambda: len(refreshed) == 2, qapp)
    assert slot_text(library, 0) == " 1  Effect 0"
