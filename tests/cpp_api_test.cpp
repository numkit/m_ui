// tests/cpp_api_test.cpp
// Direct C++ and .m evaluation tests for numkit/m_ui DOM, uigridlayout,
// ItemsData synchronization, and typed matlab.ui.eventdata.* dispatch.

#include <gtest/gtest.h>

#include <numkit/engine/engine.hpp>
#include <numkit/graphics.hpp>
#include <numkit/m_lang/lang.hpp>
#include <numkit/m_ui.hpp>
#include <numkit/math.hpp>
#include <numkit/str.hpp>
#include <numkit/table.hpp>
#include <numkit/value/coercions.hpp>

namespace {

void setupEngine(numkit::Engine &eng)
{
    numkit::m_lang::installLanguageRuntime(eng);
    numkit::math::install(eng);
    numkit::str::install(eng);
    numkit::table::install(eng);
    numkit::m_ui::install(eng);
}

TEST(MUiDomTest, UiFigureGridLayoutAutoPlacementAndSpans)
{
    numkit::Engine eng;
    setupEngine(eng);

    const auto res = eng.evalSafe(
        "fig = uifigure(Name=\"DSP Studio\", Position=[100 100 800 600]);\n"
        "gl = uigridlayout(fig, [3 2], RowHeight={'fit', 200, '1x'}, ColumnWidth={220, '1x'}, "
        "                  Padding=[10 10 10 10], RowSpacing=10, ColumnSpacing=10);\n"
        "pnl = uipanel(gl, Title=\"Controls\");\n"
        "ax = uiaxes(gl);\n"
        "ax.Layout.Row = [1 2];\n"
        "ax.Layout.Column = 2;\n"
        "btn = uibutton(gl, Text=\"Apply\");\n"
        "tbl = uitable(gl, Data=reshape(1:16, 4, 4));\n"
        "tbl.Layout.Row = 3;\n"
        "tbl.Layout.Column = [1 2];\n"
        "plot(ax, 1:10, (1:10).^2);\n"
        "axCls = class(ax);\n"
        "isAx = isa(ax, 'matlab.graphics.axis.Axes');\n"
        "axPos = ax.Position;\n"
        "tblPos = tbl.Position;\n"
        "btnRow = btn.Layout.Row;\n"
    );
    ASSERT_TRUE(res.ok) << res.errorMessage.c_str();
    EXPECT_EQ(eng.getVariable("axCls")->toString().as_ref(), keel::StringRef("matlab.ui.control.UIAxes"));
    EXPECT_TRUE(eng.getVariable("isAx")->toBool());
    EXPECT_DOUBLE_EQ(eng.getVariable("btnRow")->toScalar(), 2.0);

    keel::ArenaTemp scratch = keel::get_scratch(eng.allocator());
    const auto axPos = numkit::coerce::viewDouble(*eng.getVariable("axPos"), scratch);
    const auto tblPos = numkit::coerce::viewDouble(*eng.getVariable("tblPos"), scratch);
    ASSERT_EQ(axPos.size(), 4u);
    ASSERT_EQ(tblPos.size(), 4u);
    // Column 1 is 220px + 10px pad + 10px colSpacing -> Column 2 starts at left = 241 (1-based), width = 800 - 20 - 220 - 10 = 550.
    EXPECT_NEAR(axPos[0], 241.0, 1e-6);
    EXPECT_NEAR(axPos[2], 550.0, 1e-6);
    // Table spans columns [1 2] -> left = 11, width = 780.
    EXPECT_NEAR(tblPos[0], 11.0, 1e-6);
    EXPECT_NEAR(tblPos[2], 780.0, 1e-6);
}

TEST(MUiDomTest, ItemsDataSyncAndCallbackEventData)
{
    numkit::Engine eng;
    setupEngine(eng);

    const auto res = eng.evalSafe(
        "fig = uifigure();\n"
        "dd = uidropdown(fig, Items={\"Hann\", \"Hamming\", \"Blackman\"}, ItemsData=[10, 20, 30]);\n"
        "v1 = dd.Value;\n"
        "dd.ValueIndex = 3;\n"
        "v3 = dd.Value;\n"
        "lbl = uilabel(fig, Text=\"init\");\n"
        "sld = uislider(fig, Limits=[0 1000], Value=100, "
        "    ValueChangedFcn=@(src, ev) set(lbl, 'Text', sprintf('%s:%.0f->%.0f', ev.EventName, ev.PreviousValue, ev.Value)));\n"
    );
    ASSERT_TRUE(res.ok) << res.errorMessage.c_str();
    EXPECT_DOUBLE_EQ(eng.getVariable("v1")->toScalar(), 10.0);
    EXPECT_DOUBLE_EQ(eng.getVariable("v3")->toScalar(), 30.0);

    const keel::i32 figId = numkit::graphicsHandleIdOf(*eng.getVariable("fig"));
    const keel::i32 sldId = numkit::graphicsHandleIdOf(*eng.getVariable("sld"));
    ASSERT_GT(figId, 0);
    ASSERT_GT(sldId, 0);

    numkit::m_ui::UiInteractionEvent ev;
    ev.kind = numkit::m_ui::UiInteractionKind::SetScalar;
    ev.figId = figId;
    ev.nodeId = sldId;
    ev.scalarVal = 440.0;
    numkit::m_ui::dispatchUiInteraction(eng, ev);

    const auto check = eng.evalSafe("outTxt = lbl.Text; outVal = sld.Value;");
    ASSERT_TRUE(check.ok) << check.errorMessage.c_str();
    EXPECT_EQ(eng.getVariable("outTxt")->toString().as_ref(), keel::StringRef("ValueChanged:100->440"));
    EXPECT_DOUBLE_EQ(eng.getVariable("outVal")->toScalar(), 440.0);
}

TEST(MUiDomTest, TabsTreeTableButtonGroupAndProgressDialog)
{
    numkit::Engine eng;
    setupEngine(eng);

    const auto res = eng.evalSafe(
        "fig = uifigure();\n"
        "tg = uitabgroup(fig, SelectionChangedFcn=@(s,e) assignin('base', 'tabSelTitle', e.NewValue.Title));\n"
        "t1 = uitab(tg, Title='Time');\n"
        "t2 = uitab(tg, Title='Spectrum');\n"
        "bg = uibuttongroup(t1, SelectionChangedFcn=@(s,e) assignin('base', 'bgSelText', e.NewValue.Text));\n"
        "tb1 = uitogglebutton(bg, Text='Mode A');\n"
        "tb2 = uitogglebutton(bg, Text='Mode B');\n"
        "tr = uitree(t1, 'checkbox', SelectionChangedFcn=@(s,e) assignin('base', 'treeSel', e.NewValue.Text));\n"
        "n1 = uitreenode(tr, Text='Root');\n"
        "n2 = uitreenode(n1, Text='Sensor 1');\n"
        "expand(tr);\n"
        "lnk = uihyperlink(t1, Text='Docs', URL='https://example.com', "
        "    HyperlinkClickedFcn=@(s,e) assignin('base', 'linkHit', e.EventName));\n"
        "htm = uihtml(t1, HTMLSource='<b>Status</b>');\n"
        "ut = uitable(t2, Data={10, true; 20, false}, ColumnEditable=[true, true], "
        "    CellEditCallback=@(s,e) assignin('base', 'cellEdited', e.NewData));\n"
        "pd = uiprogressdlg(fig, Title='Running', Message='Step 1', Value=0.25, Cancelable='on');\n"
    );
    ASSERT_TRUE(res.ok) << res.errorMessage.c_str();

    const keel::i32 figId = numkit::graphicsHandleIdOf(*eng.getVariable("fig"));
    const keel::i32 t2Id  = numkit::graphicsHandleIdOf(*eng.getVariable("t2"));
    const keel::i32 tb2Id = numkit::graphicsHandleIdOf(*eng.getVariable("tb2"));
    const keel::i32 n1Id  = numkit::graphicsHandleIdOf(*eng.getVariable("n1"));
    const keel::i32 n2Id  = numkit::graphicsHandleIdOf(*eng.getVariable("n2"));
    const keel::i32 lnkId = numkit::graphicsHandleIdOf(*eng.getVariable("lnk"));
    const keel::i32 utId  = numkit::graphicsHandleIdOf(*eng.getVariable("ut"));
    EXPECT_TRUE(numkit::gfx::isUiTreeNodeExpanded(numkit::gfx::scene(eng), n1Id));

    // 1. Select Tab 2 using direct UiTab nodeId (matches UiFigurePresenter)
    {
        numkit::m_ui::UiInteractionEvent ev;
        ev.kind = numkit::m_ui::UiInteractionKind::SelectTab;
        ev.figId = figId;
        ev.nodeId = t2Id;
        numkit::m_ui::dispatchUiInteraction(eng, ev);
        EXPECT_EQ(eng.getVariable("tabSelTitle")->toString().as_ref(), keel::StringRef("Spectrum"));
    }

    // 2. Toggle second button in ButtonGroup -> mutual exclusion
    {
        numkit::m_ui::UiInteractionEvent ev;
        ev.kind = numkit::m_ui::UiInteractionKind::ToggleValue;
        ev.figId = figId;
        ev.nodeId = tb2Id;
        ev.boolVal = true;
        numkit::m_ui::dispatchUiInteraction(eng, ev);
        EXPECT_EQ(eng.getVariable("bgSelText")->toString().as_ref(), keel::StringRef("Mode B"));
        ASSERT_TRUE(eng.evalSafe("tb1Val = tb1.Value; tb2Val = tb2.Value;").ok);
        EXPECT_FALSE(eng.getVariable("tb1Val")->toBool());
        EXPECT_TRUE(eng.getVariable("tb2Val")->toBool());
    }

    // 3. Select & check tree node using direct UiTreeNode nodeId
    {
        numkit::m_ui::UiInteractionEvent selEv;
        selEv.kind = numkit::m_ui::UiInteractionKind::SelectTreeNode;
        selEv.figId = figId;
        selEv.nodeId = n2Id;
        numkit::m_ui::dispatchUiInteraction(eng, selEv);
        EXPECT_EQ(eng.getVariable("treeSel")->toString().as_ref(), keel::StringRef("Sensor 1"));

        numkit::m_ui::UiInteractionEvent chkEv;
        chkEv.kind = numkit::m_ui::UiInteractionKind::ToggleTreeNodeCheck;
        chkEv.figId = figId;
        chkEv.nodeId = n2Id;
        chkEv.boolVal = true;
        numkit::m_ui::dispatchUiInteraction(eng, chkEv);
        ASSERT_TRUE(eng.evalSafe("nChk = numel(tr.CheckedNodes);").ok);
        EXPECT_DOUBLE_EQ(eng.getVariable("nChk")->toScalar(), 1.0);
    }

    // 4. Hyperlink click + Table cell edit + Progress cancel via dialogId
    {
        numkit::m_ui::UiInteractionEvent lnkEv;
        lnkEv.kind = numkit::m_ui::UiInteractionKind::ButtonPush;
        lnkEv.figId = figId;
        lnkEv.nodeId = lnkId;
        numkit::m_ui::dispatchUiInteraction(eng, lnkEv);
        EXPECT_EQ(eng.getVariable("linkHit")->toString().as_ref(), keel::StringRef("HyperlinkClicked"));

        numkit::m_ui::UiInteractionEvent cellEv;
        cellEv.kind = numkit::m_ui::UiInteractionKind::EditTableCell;
        cellEv.figId = figId;
        cellEv.nodeId = utId;
        cellEv.row1 = 1;
        cellEv.col1 = 1;
        cellEv.textVal = keel::String::from("99.5");
        numkit::m_ui::dispatchUiInteraction(eng, cellEv);
        EXPECT_DOUBLE_EQ(eng.getVariable("cellEdited")->toScalar(), 99.5);

        const auto dlgs = numkit::m_ui::activeDialogsForFigure(eng, figId);
        ASSERT_EQ(dlgs.size(), 1u);
        numkit::m_ui::UiInteractionEvent cancelEv;
        cancelEv.kind = numkit::m_ui::UiInteractionKind::ProgressCancel;
        cancelEv.figId = figId;
        cancelEv.dialogId = dlgs[0].dialogId;
        numkit::m_ui::dispatchUiInteraction(eng, cancelEv);
        ASSERT_TRUE(eng.evalSafe("wasCanceled = pd.CancelRequested; close(pd);").ok);
        EXPECT_TRUE(eng.getVariable("wasCanceled")->toBool());
        EXPECT_TRUE(numkit::m_ui::activeDialogsForFigure(eng, figId).empty());
    }
}

} // namespace
