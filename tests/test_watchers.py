"""The watchers themselves (watchers.py): each kind of trouble is seen. Each test takes what was found, so that it does not fail for it."""
import threading

import pytest

import watchers

pytest.importorskip("PySide6")
from PySide6.QtCore import QTimer, qWarning                                       # noqa: E402
from PySide6.QtWidgets import QLabel                                              # noqa: E402
from conftest import themed_app                                                   # noqa: E402


def taken():
    seen, watchers.found[:] = list(watchers.found), []
    return seen


@pytest.fixture(scope="module")
def qapp():
    app = themed_app()
    watchers.install()
    return app


def test_an_exception_in_a_slot_is_seen(qapp):
    def slot():
        raise ValueError("in a slot")
    QTimer.singleShot(0, slot)
    for _ in range(5):
        qapp.processEvents()
    assert any("in a slot" in e for e in taken())


def test_an_exception_in_a_thread_is_seen(qapp):
    def work():
        raise KeyError("in a thread")
    t = threading.Thread(target=work)
    t.start()
    t.join()
    assert any("in a thread" in e for e in taken())


def test_a_qt_warning_is_seen(qapp):
    qWarning("something is odd")
    assert any("qt-warning: something is odd" in e for e in taken())


def test_a_widget_touched_from_another_thread_is_seen(qapp):
    label = QLabel()
    t = threading.Thread(target=lambda: label.text())
    t.start()
    t.join()
    assert any("wrong-thread: QLabel.text()" in e for e in taken())
