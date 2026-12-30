"""Effect builder: drag a knob's box up or down to reorder the pedal's knobs (#50)."""
from PySide6.QtCore import QEvent, QPoint, QPointF, Qt
from PySide6.QtGui import QMouseEvent
from PySide6.QtWidgets import QApplication, QScrollArea

from gp100mods import fxbuilder as fx
from gp100mods.app.fx_page import KnobRow, SwitchRow
from gp100mods.fxbuilder.graph import Graph
from test_editor_gui import wait_for, qapp  # noqa: F401
from test_fx_page import page  # noqa: F401


def chorus(page, extra=()):
    g = Graph.load(fx.recipes_dir() / "harm_trem.ogfx")
    for name in extra:
        g.add_control(name)
    page.load_graph(g)
    QApplication.processEvents()
    return [c["name"] for c in page.graph.controls]


def names(page):
    return [c["name"] for c in page.graph.controls]


def shown(page):
    """The knob boxes in the column, top to bottom, and no other one left anywhere."""
    box = page.knob_rows[0].parentWidget()
    rows = [w for w in box.findChildren(KnobRow) + box.findChildren(SwitchRow) if w.isVisible()]
    assert len(rows) == len(page.graph.controls)
    assert page.knobs.count() == len(rows)                    # no gap left over
    return [w.index for w in sorted(rows, key=lambda w: w.y())]


def send(widget, kind, at: QPointF, button=Qt.LeftButton, buttons=Qt.LeftButton):
    local = QPointF(widget.mapFromGlobal(at.toPoint()))
    QApplication.sendEvent(widget, QMouseEvent(kind, local, at, button, buttons, Qt.NoModifier))


def take(page, index):
    row = page.knob_rows[index]
    at = QPointF(row.mapToGlobal(QPoint(6, 10)))
    send(row, QEvent.MouseButtonPress, at)
    return row, at


def move(row, at, dy):
    to = at + QPointF(0, dy)
    send(row, QEvent.MouseMove, to, Qt.NoButton)
    return to


def drop(row, at):
    send(row, QEvent.MouseButtonRelease, at, buttons=Qt.NoButton)


def drag(page, qapp, index, to):
    before = names(page)
    row, at = take(page, index)
    target = page.knob_rows[to]
    middle = target.y() + target.height() // 2                  # its edge has to pass the neighbour's middle
    dy = middle + 3 - (row.y() + row.height()) if to > index else middle - 3 - row.y()
    for step in (0.3, 0.7, 1.0):
        end = move(row, at, dy * step)
    drop(row, end)
    assert wait_for(lambda: names(page) != before, qapp)
    QApplication.processEvents()


def test_move_control_takes_the_links_along():
    g = Graph.load(fx.recipes_dir() / "harm_trem.ogfx")
    linked = lambda: [(g.controls[m["control"]]["name"], m["node"], m["param"]) for m in g.maps]
    before, order = linked(), [c["name"] for c in g.controls]
    g.move_control(0, 2)
    assert [c["name"] for c in g.controls] == [order[1], order[2], order[0], *order[3:]]
    assert linked() == before and g.undo() and [c["name"] for c in g.controls] == order and linked() == before
    assert g.redo() and linked() == before and [c["name"] for c in g.controls][2] == order[0]
    g.undo()
    for bad in ((0, 0), (0, len(order)), (-1, 0)):
        g.move_control(*bad)
    assert [c["name"] for c in g.controls] == order and g.redo()      # nothing was done, so redo is still there


def test_drag_down_and_up(page, qapp):
    order = chorus(page, extra=["One", "Two"])
    drag(page, qapp, 0, 2)
    assert names(page) == [order[1], order[2], order[0], *order[3:]]
    assert shown(page) == list(range(len(order)))
    drag(page, qapp, 2, 0)
    assert names(page) == order and shown(page) == list(range(len(order)))
    drag(page, qapp, len(order) - 1, 0)
    assert names(page) == [order[-1], *order[:-1]]


def test_an_open_box_moves_with_its_knob(page, qapp):
    order = chorus(page, extra=["One", "Two"])
    page.knob_rows[0].more.setChecked(True)
    QApplication.processEvents()
    assert page.knob_rows[0].height() > 2 * page.knob_rows[1].height()
    drag(page, qapp, 0, 1)
    assert names(page)[1] == order[0]
    assert [r.more.isChecked() for r in page.knob_rows][:3] == [False, True, False]
    assert shown(page) == list(range(len(order)))


def test_a_click_is_no_drag(page, qapp):
    order = chorus(page)
    steps = len(page.graph._undo)
    row, at = take(page, 0)
    drop(row, move(row, at, 3))
    assert names(page) == order and shown(page) == list(range(len(order))) and len(page.graph._undo) == steps


def test_slider_and_buttons_still_work(page, qapp):
    order = chorus(page)
    row = page.knob_rows[0]
    row.more.click()
    assert row.details.isVisible()
    row.slider.setValue(1000)
    assert page.knob_values[order[0]] == page.graph.controls[0]["max"]
    assert row.cursor().shape() == Qt.OpenHandCursor and row.slider.cursor().shape() == Qt.ArrowCursor


def test_undo_in_the_middle_of_a_drag_leaves_no_box_behind(page, qapp):
    order = chorus(page, extra=["One", "Two"])
    drag(page, qapp, 0, 1)
    moved = names(page)
    row, at = take(page, 0)
    move(row, at, 80)
    page.undo()
    QApplication.processEvents()
    assert names(page) == order and shown(page) == list(range(len(order)))
    drop(page.knob_rows[0], at)
    page.redo()
    assert names(page) == moved and shown(page) == list(range(len(order)))


def test_a_long_panel_scrolls_while_dragging(page, qapp):
    order = chorus(page, extra=["One", "Two", "Three", "Four"])
    page.resize(900, 420)
    QApplication.processEvents()
    area = page.knob_rows[0].parentWidget()
    while not isinstance(area, QScrollArea):
        area = area.parentWidget()
    bar = area.verticalScrollBar()
    assert bar.maximum() > 0
    bar.setValue(0)
    row, at = take(page, 0)
    bottom = area.viewport().mapToGlobal(QPoint(0, area.viewport().height())).y()
    for _ in range(30):
        send(row, QEvent.MouseMove, QPointF(at.x(), bottom + 20), Qt.NoButton)
        QApplication.processEvents()
    assert bar.value() > 0
    drop(row, QPointF(at.x(), bottom + 20))
    assert wait_for(lambda: names(page) != order, qapp)
    assert names(page).index(order[0]) >= 3 and shown(page) == list(range(len(order)))
