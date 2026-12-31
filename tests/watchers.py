"""What a test's asserts do not see, though a person would: an exception that Qt swallows, a Qt warning, widgets touched from another
thread (random crashes, worse on Windows). conftest.py fails the test that causes one. Watchers only look, they change nothing."""
import sys
import threading
import traceback

# Qt messages that come from the headless platform of the tests, not from the app
NOISE = ("This plugin does not support propagateSizeHints()", "This plugin does not support raise()",
         "This plugin does not support grabbing the keyboard", "QFont::setPointSizeF",
         "QFontDatabase: Cannot find font directory")            # Windows, once: at the first widget that needs a font

found: list[str] = []
_installed = False


def add(kind: str, text: str, where: str = ""):
    entry = f"{kind}: {text}" + (f"\n{where}" if where else "")
    if entry not in found:
        found.append(entry)


def excepthook(etype, value, tb):
    add("exception", f"{etype.__name__}: {value}", "".join(traceback.format_tb(tb)[-8:]))


def thread_excepthook(a):
    add("exception", f"{a.exc_type.__name__}: {a.exc_value} (thread {getattr(a.thread, 'name', '?')})",
        "".join(traceback.format_tb(a.exc_traceback)[-8:]))


def _stack() -> str:
    return "".join(traceback.format_list([f for f in traceback.extract_stack(limit=20) if f.filename != __file__][-8:]))


def install():
    """Once for the whole run: the Qt message handler, and a look at the thread on every method of every widget class."""
    global _installed
    if _installed:
        return
    from PySide6 import QtWidgets
    from PySide6.QtCore import QtMsgType, qInstallMessageHandler

    def on_qt(kind, _context, message):
        if kind in (QtMsgType.QtWarningMsg, QtMsgType.QtCriticalMsg, QtMsgType.QtFatalMsg) and not any(n in message for n in NOISE):
            add("qt-warning", message.strip(), _stack())
    qInstallMessageHandler(on_qt)
    _installed = True

    main = threading.main_thread()
    for cls in list(vars(QtWidgets).values()):
        if not (isinstance(cls, type) and issubclass(cls, QtWidgets.QWidget)):
            continue
        for name, fn in list(vars(cls).items()):
            if name.startswith("_") or isinstance(fn, type) or type(fn).__name__ not in ("method_descriptor", "builtin_function_or_method", "function"):
                continue

            def wrapped(*a, __fn=fn, __name=f"{cls.__name__}.{name}", **k):
                thread = threading.current_thread()
                if thread is not main:
                    add("wrong-thread", f"{__name}() from thread {thread.name!r}, not the GUI thread", _stack())
                return __fn(*a, **k)
            try:
                setattr(cls, name, wrapped)
            except (TypeError, AttributeError):
                pass
