// src/events_dispatch.cpp
//
// Interactive GuiKit -> GraphicsScene widget/dialog mutation & callback router.

#include "m_ui_internal.hpp"

#include <keel/arena.h>
#include <keel/math.h>
#include <keel/number.h>
#include <numkit/table.hpp>
#include <numkit/value/cell_ops.hpp>
#include <numkit/value/coercions.hpp>
#include <numkit/value/object.hpp>
#include <numkit/value/string_ops.hpp>
#include <numkit/value/struct_ops.hpp>

namespace numkit::m_ui {

namespace {

bool mutateTableDataCell(const Value &oldData, keel::usize row0, keel::usize col0,
                         const Value &rawTextVal, Value &newDataOut,
                         Value &prevElemOut, Value &newElemOut,
                         keel::String &errOut, keel::Allocator *mr)
{
    errOut.clear();
    const keel::String txt = rawTextVal.toString();
    newDataOut = oldData;

    if (oldData.isNumeric() && !oldData.isComplex()) {
        if (row0 >= oldData.dims().rows() || col0 >= oldData.dims().cols())
            return false;
        const keel::usize lin = row0 + col0 * oldData.dims().rows();
        keel::ArenaTemp scratch = keel::get_scratch(mr);
        prevElemOut = Value::scalar(coerce::viewDouble(oldData, scratch)[lin], mr);
        auto parsed = keel::parse_f64(txt.as_ref().trim());
        if (!parsed.is_ok()) {
            errOut = keel::String::from("Input must be a valid number.");
            newElemOut = Value::scalar(keel::Limits<keel::f64>::quiet_nan(), mr);
            return false;
        }
        Value copy = Value::matrix(oldData.dims().rows(), oldData.dims().cols(), ValueType::DOUBLE, mr);
        coerce::copyAsDouble(oldData, copy.dataMut<keel::f64>());
        copy.dataMut<keel::f64>()[lin] = parsed.value();
        newElemOut = Value::scalar(parsed.value(), mr);
        newDataOut = keel::move(copy);
        return true;
    }
    if (oldData.isLogical()) {
        if (row0 >= oldData.dims().rows() || col0 >= oldData.dims().cols())
            return false;
        const keel::usize lin = row0 + col0 * oldData.dims().rows();
        prevElemOut = Value::logicalScalar(oldData.logicalSpan().data()[lin] != 0, mr);
        const bool next = (txt == "1" || gfx::asciiEqualNoCase(txt, "true") || gfx::asciiEqualNoCase(txt, "on"));
        Value copy = oldData;
        copy.logicalSpanMut().data()[lin] = next ? 1u : 0u;
        newElemOut = Value::logicalScalar(next, mr);
        newDataOut = keel::move(copy);
        return true;
    }
    if (oldData.isCell()) {
        if (row0 >= oldData.dims().rows() || col0 >= oldData.dims().cols())
            return false;
        const keel::usize lin = row0 + col0 * oldData.dims().rows();
        prevElemOut = cells::at(oldData, lin);
        Value nextElem = Value::fromString(txt, mr);
        if (prevElemOut.isNumeric() && !prevElemOut.isComplex() && prevElemOut.numel() == 1) {
            auto parsed = keel::parse_f64(txt.as_ref().trim());
            if (!parsed.is_ok()) {
                errOut = keel::String::from("Input must be a valid number.");
                newElemOut = Value::scalar(keel::Limits<keel::f64>::quiet_nan(), mr);
                return false;
            }
            nextElem = Value::scalar(parsed.value(), mr);
        } else if (prevElemOut.isLogical() && prevElemOut.numel() == 1) {
            const bool b = (txt == "1" || gfx::asciiEqualNoCase(txt, "true") || gfx::asciiEqualNoCase(txt, "on"));
            nextElem = Value::logicalScalar(b, mr);
        }
        Value copy = oldData;
        cells::atMut(copy, lin) = nextElem;
        newElemOut = keel::move(nextElem);
        newDataOut = keel::move(copy);
        return true;
    }
    if (oldData.isString()) {
        if (row0 >= oldData.dims().rows() || col0 >= oldData.dims().cols())
            return false;
        const keel::usize lin = row0 + col0 * oldData.dims().rows();
        prevElemOut = Value::fromString(strings::isMissing(oldData, lin) ? "" : strings::elemRef(oldData, lin), mr);
        Value copy = oldData;
        strings::elemSet(copy, lin, txt.as_ref());
        newElemOut = Value::fromString(txt, mr);
        newDataOut = keel::move(copy);
        return true;
    }
    if (table::istabular(oldData, mr).toBool()) {
        const Value cellMat = table::table2cell(oldData, mr);
        Value nextCell, prevEl, nextEl;
        if (!mutateTableDataCell(cellMat, row0, col0, rawTextVal, nextCell, prevEl, nextEl, errOut, mr))
            return false;
        prevElemOut = prevEl;
        newElemOut = nextEl;
        Value tsOpts[2] = {Value::fromString("ToScalar", mr), Value::logicalScalar(true, mr)};
        const Value asStruct = table::table2struct(oldData, keel::ArrayRef<Value>(tsOpts, 2u), mr);
        keel::Array<Value> opts(mr);
        if (asStruct.isStruct()) {
            const auto fnames = structs::fieldNamesInOrder(asStruct, mr);
            if (!fnames.empty()) {
                Value vnCell = cells::create(1u, fnames.size(), mr);
                for (keel::usize k = 0; k < fnames.size(); ++k)
                    cells::atMut(vnCell, k) = Value::fromString(fnames[k], mr);
                opts.push_back(Value::fromString("VariableNames", mr));
                opts.push_back(keel::move(vnCell));
            }
        }
        newDataOut = table::cell2table(nextCell, opts.as_ref(), mr);
        return true;
    }
    return false;
}

} // namespace

void dispatchUiInteraction(Engine &engine, const UiInteractionEvent &ev)
{
    auto &sess = detail::ensureSession(engine);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();

    if (ev.kind == UiInteractionKind::DialogDismiss) {
        for (keel::usize i = 0; i < sess.dialogs.size(); ++i) {
            if (sess.dialogs[i].dialogId == ev.dialogId) {
                UiModalDialogState dlg = keel::move(sess.dialogs[i]);
                sess.dialogs.erase(i);
                ++sess.dialogGeneration;

                const keel::i32 selIdx1 = (ev.index1 >= 1 && keel::as<keel::usize>(ev.index1) <= dlg.options.size())
                    ? ev.index1 : dlg.cancelOption;
                const keel::String selText = (selIdx1 >= 1 && keel::as<keel::usize>(selIdx1) <= dlg.options.size())
                    ? dlg.options[keel::as<keel::usize>(selIdx1 - 1)].clone() : keel::String{};

                detail::ActiveConfirmResult cr;
                cr.resolved = true;
                cr.selectedIndex1 = selIdx1;
                cr.selectedOption = selText.clone();
                sess.confirmResults.put(dlg.dialogId, keel::move(cr));

                if (!dlg.closeFcn.isEmpty()) {
                    const Value src = scene.hasNode(dlg.figId) ? scene.makeHandleValue(dlg.figId, mr) : scene.makeEmptyPlaceholder(mr);
                    static constexpr keel::StringRef kNames[] = {"SelectedOption", "SelectedOptionIndex"};
                    Value vals[2] = {Value::fromString(selText, mr), Value::scalar(keel::as<keel::f64>(selIdx1), mr)};
                    const Value evObj = detail::makeEventDataObject(
                        "matlab.ui.eventdata.DialogResponseData", "DialogClosed", src, kNames, vals, mr);
                    detail::invokeUiCallback(engine, dlg.figId, dlg.closeFcn, evObj);
                }
                return;
            }
        }
        return;
    }

    if (ev.kind == UiInteractionKind::ProgressCancel) {
        gfx::NodeId pNodeId = ev.nodeId;
        if (pNodeId <= 0 || !scene.hasNode(pNodeId)) {
            for (keel::usize i = 0; i < sess.dialogs.size(); ++i) {
                if (sess.dialogs[i].dialogId == ev.dialogId) {
                    pNodeId = sess.dialogs[i].progressNodeId;
                    break;
                }
            }
        }
        if (pNodeId > 0 && scene.hasNode(pNodeId) && scene.hasProperty(pNodeId, "CancelRequested")) {
            scene.setProperty(pNodeId, "CancelRequested", Value::logicalScalar(true, mr), mr);
            ++sess.dialogGeneration;
        }
        return;
    }

    if (ev.kind == UiInteractionKind::CloseFigure) {
        const gfx::NodeId fid = ev.figId != gfx::kInvalidNodeId ? ev.figId : ev.nodeId;
        if (!scene.hasNode(fid)) return;
        const Value src = scene.makeHandleValue(fid, mr);
        const Value cb = scene.getProperty(fid, "CloseRequestFcn", mr);
        const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.CloseRequestData", "Close", src, {}, {}, mr);
        if (cb.isEmpty() || (cb.isText() && cb.toString().empty())) scene.closeFigure(fid, true);
        else detail::invokeUiCallback(engine, fid, cb, evObj);
        return;
    }

    if (ev.kind == UiInteractionKind::FigureMouseDown ||
        ev.kind == UiInteractionKind::FigureMouseMove ||
        ev.kind == UiInteractionKind::FigureMouseUp) {
        const gfx::NodeId fid = (ev.figId != gfx::kInvalidNodeId) ? ev.figId : ev.nodeId;
        if (!scene.hasNode(fid) || scene.classOf(fid) != gfx::ClassId::Figure)
            return;
        Value pt = Value::matrix(1u, 2u, ValueType::DOUBLE, mr);
        pt.dataMut<keel::f64>()[0] = ev.scalarVal;
        pt.dataMut<keel::f64>()[1] = ev.scalarVal2;
        scene.setProperty(fid, "CurrentPoint", pt, mr);

        keel::StringRef cbProp = "WindowButtonDownFcn";
        keel::StringRef evtName = "WindowMousePress";
        if (ev.kind == UiInteractionKind::FigureMouseMove) {
            cbProp = "WindowButtonMotionFcn";
            evtName = "WindowMouseMotion";
        } else if (ev.kind == UiInteractionKind::FigureMouseUp) {
            cbProp = "WindowButtonUpFcn";
            evtName = "WindowMouseRelease";
        }
        const Value cb = scene.getProperty(fid, cbProp, mr);
        if (!cb.isEmpty()) {
            const Value figSrc = scene.makeHandleValue(fid, mr);
            static constexpr keel::StringRef kNames[] = {"Point"};
            Value vals[1] = {pt};
            const Value evObj = detail::makeEventDataObject(
                "matlab.ui.eventdata.WindowMouseData", evtName, figSrc, kNames, vals, mr);
            detail::invokeUiCallback(engine, fid, cb, evObj);
        }
        return;
    }

    if (!scene.hasNode(ev.nodeId))
        return;

    const gfx::ClassId cls = scene.classOf(ev.nodeId);
    const Value src = scene.makeHandleValue(ev.nodeId, mr);

    switch (ev.kind) {
    case UiInteractionKind::ButtonPush:
        if (cls == gfx::ClassId::UiHyperlink) {
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.HyperlinkClickedData", "HyperlinkClicked", src, {}, {}, mr);
            if (scene.hasProperty(ev.nodeId, "HyperlinkClickedFcn"))
                detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "HyperlinkClickedFcn", mr), evObj);
            if (scene.hasProperty(ev.nodeId, "ClickedFcn"))
                detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "ClickedFcn", mr), evObj);
        } else if (scene.hasProperty(ev.nodeId, "ButtonPushedFcn")) {
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.ButtonPushedData", "ButtonPushed", src, {}, {}, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "ButtonPushedFcn", mr), evObj);
        }
        break;
    case UiInteractionKind::ToggleValue: {
        if (cls == gfx::ClassId::UiToggleTool) {
            scene.setProperty(ev.nodeId, "State", Value::fromString(ev.boolVal ? "on" : "off", mr), mr);
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.ButtonPushedData", "Clicked", src, {}, {}, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "ClickedCallback", mr), evObj);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, ev.boolVal ? "OnCallback" : "OffCallback", mr), evObj);
            break;
        }
        const gfx::NodeId parentId = scene.parentOf(ev.nodeId);
        const bool inBtnGroup = (parentId > 0 && scene.classOf(parentId) == gfx::ClassId::UiButtonGroup);
        const Value prevGroupSel = inBtnGroup ? scene.getProperty(parentId, "SelectedObject", mr) : Value();
        const Value prev = scene.getProperty(ev.nodeId, "Value", mr);
        const Value next = Value::logicalScalar(ev.boolVal, mr);
        scene.setProperty(ev.nodeId, "Value", next, mr);
        if (scene.hasProperty(ev.nodeId, "ValueChangedFcn")) {
            static constexpr keel::StringRef kNames[] = {"Value", "PreviousValue"};
            Value vals[2] = {next, prev};
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.ValueChangedData", "ValueChanged", src, kNames, vals, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "ValueChangedFcn", mr), evObj);
        }
        if (inBtnGroup && ev.boolVal && scene.hasNode(parentId)) {
            const Value newGroupSel = scene.getProperty(parentId, "SelectedObject", mr);
            const Value bgHandle = scene.makeHandleValue(parentId, mr);
            static constexpr keel::StringRef kNames[] = {"OldValue", "NewValue", "Selection", "PreviousSelection"};
            Value vals[4] = {prevGroupSel, newGroupSel, newGroupSel, prevGroupSel};
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.SelectionChangedData", "SelectionChanged", bgHandle, kNames, vals, mr);
            detail::invokeUiCallback(engine, parentId, scene.getProperty(parentId, "SelectionChangedFcn", mr), evObj);
        }
        break;
    }
    case UiInteractionKind::ChangingScalar:
        if (scene.hasProperty(ev.nodeId, "ValueChangingFcn")) {
            static constexpr keel::StringRef kNames[] = {"Value"};
            Value vals[1] = {Value::scalar(ev.scalarVal, mr)};
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.ValueChangingData", "ValueChanging", src, kNames, vals, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "ValueChangingFcn", mr), evObj);
        }
        break;
    case UiInteractionKind::SetScalar: {
        const Value prev = scene.getProperty(ev.nodeId, "Value", mr);
        keel::f64 v = ev.scalarVal;
        if (scene.hasProperty(ev.nodeId, "Limits")) {
            const Value lim = scene.getProperty(ev.nodeId, "Limits", mr);
            if (lim.isNumeric() && lim.numel() >= 2) {
                keel::ArenaTemp scratch = keel::get_scratch(mr);
                const keel::ArrayRef<keel::f64> lv = coerce::viewDouble(lim, scratch);
                v = keel::clamp(v, lv[0], lv[1]);
            }
        }
        if (scene.hasProperty(ev.nodeId, "RoundFractionalValues")
            && gfx::asciiEqualNoCase(scene.getProperty(ev.nodeId, "RoundFractionalValues", mr).toString(), "on")) {
            v = keel::round(v);
        }
        const Value next = Value::scalar(v, mr);
        scene.setProperty(ev.nodeId, "Value", next, mr);
        if (scene.hasProperty(ev.nodeId, "ValueChangedFcn")) {
            static constexpr keel::StringRef kNames[] = {"Value", "PreviousValue"};
            Value vals[2] = {next, prev};
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.ValueChangedData", "ValueChanged", src, kNames, vals, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "ValueChangedFcn", mr), evObj);
        }
        break;
    }
    case UiInteractionKind::SetRange: {
        const Value prev = scene.getProperty(ev.nodeId, "Value", mr);
        Value next = Value::matrix(1, 2, ValueType::DOUBLE, mr);
        next.dataMut<keel::f64>()[0] = keel::min(ev.scalarVal, ev.scalarVal2);
        next.dataMut<keel::f64>()[1] = keel::max(ev.scalarVal, ev.scalarVal2);
        scene.setProperty(ev.nodeId, "Value", next, mr);
        if (scene.hasProperty(ev.nodeId, "ValueChangedFcn")) {
            static constexpr keel::StringRef kNames[] = {"Value", "PreviousValue"};
            Value vals[2] = {next, prev};
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.ValueChangedData", "ValueChanged", src, kNames, vals, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "ValueChangedFcn", mr), evObj);
        }
        break;
    }
    case UiInteractionKind::ChangingText:
        if (scene.hasProperty(ev.nodeId, "ValueChangingFcn")) {
            static constexpr keel::StringRef kNames[] = {"Value"};
            Value vals[1] = {Value::fromString(ev.textVal, mr)};
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.ValueChangingData", "ValueChanging", src, kNames, vals, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "ValueChangingFcn", mr), evObj);
        }
        break;
    case UiInteractionKind::SetText: {
        const Value prev = scene.getProperty(ev.nodeId, "Value", mr);
        Value next;
        if (cls == gfx::ClassId::UiTextArea) {
            keel::Array<keel::StringRef> lines;
            keel::usize start = 0u;
            const keel::StringRef s = ev.textVal.as_ref();
            for (keel::usize i = 0u; i <= s.size(); ++i) {
                if (i == s.size() || s[i] == '\n') {
                    keel::StringRef ln = s.substr(start, i - start);
                    if (!ln.empty() && ln.back() == '\r') ln = ln.substr(0u, ln.size() - 1u);
                    lines.push_back(ln);
                    start = i + 1u;
                }
            }
            next = cells::create(lines.size(), 1u, mr);
            for (keel::usize i = 0u; i < lines.size(); ++i)
                cells::atMut(next, i) = Value::fromString(lines[i], mr);
        } else {
            next = Value::fromString(ev.textVal, mr);
        }
        scene.setProperty(ev.nodeId, "Value", next, mr);
        if (scene.hasProperty(ev.nodeId, "ValueChangedFcn")) {
            static constexpr keel::StringRef kNames[] = {"Value", "PreviousValue"};
            Value vals[2] = {next, prev};
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.ValueChangedData", "ValueChanged", src, kNames, vals, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "ValueChangedFcn", mr), evObj);
        }
        break;
    }
    case UiInteractionKind::SelectIndex: {
        const Value prev = scene.getProperty(ev.nodeId, "Value", mr);
        if (cls == gfx::ClassId::UiListBox && !ev.multiIndices.empty()
            && gfx::asciiEqualNoCase(scene.getProperty(ev.nodeId, "Multiselect", mr).toString(), "on")) {
            const Value items = scene.getProperty(ev.nodeId, "Items", mr);
            const Value itemsData = scene.getProperty(ev.nodeId, "ItemsData", mr);
            keel::Array<keel::i32> validIdx(mr);
            for (keel::usize i = 0; i < ev.multiIndices.size(); ++i) {
                const keel::i32 ix = ev.multiIndices[i];
                if (ix >= 1 && items.isCell() && keel::as<keel::usize>(ix) <= items.numel())
                    validIdx.push_back(ix);
            }
            if (validIdx.empty()) {
                scene.setProperty(ev.nodeId, "ValueIndex", Value::matrix(1, 0, ValueType::DOUBLE, mr), mr);
            } else {
                Value valCell = cells::create(1, validIdx.size(), mr);
                for (keel::usize i = 0; i < validIdx.size(); ++i) {
                    const keel::usize k0 = keel::as<keel::usize>(validIdx[i] - 1);
                    if (!itemsData.isEmpty() && k0 < itemsData.numel()) {
                        if (itemsData.isCell()) cells::atMut(valCell, i) = cells::at(itemsData, k0);
                        else {
                            keel::ArenaTemp scratch = keel::get_scratch(mr);
                            cells::atMut(valCell, i) = Value::scalar(coerce::viewDouble(itemsData, scratch)[k0], mr);
                        }
                    } else {
                        cells::atMut(valCell, i) = cells::at(items, k0);
                    }
                }
                if (validIdx.size() == 1u)
                    scene.setProperty(ev.nodeId, "ValueIndex", Value::scalar(keel::as<keel::f64>(validIdx[0]), mr), mr);
            }
        } else if (scene.hasProperty(ev.nodeId, "ValueIndex")) {
            scene.setProperty(ev.nodeId, "ValueIndex", Value::scalar(keel::as<keel::f64>(ev.index1), mr), mr);
        } else {
            const Value items = scene.getProperty(ev.nodeId, "Items", mr);
            if (items.isCell() && ev.index1 >= 1 && keel::as<keel::usize>(ev.index1) <= items.numel()) {
                const Value itemsData = scene.getProperty(ev.nodeId, "ItemsData", mr);
                if (!itemsData.isEmpty() && keel::as<keel::usize>(ev.index1) <= itemsData.numel()) {
                    if (itemsData.isCell())
                        scene.setProperty(ev.nodeId, "Value", cells::at(itemsData, keel::as<keel::usize>(ev.index1 - 1)), mr);
                    else {
                        keel::ArenaTemp scratch = keel::get_scratch(mr);
                        scene.setProperty(ev.nodeId, "Value", Value::scalar(coerce::viewDouble(itemsData, scratch)[keel::as<keel::usize>(ev.index1 - 1)], mr), mr);
                    }
                } else {
                    scene.setProperty(ev.nodeId, "Value", cells::at(items, keel::as<keel::usize>(ev.index1 - 1)), mr);
                }
            }
        }
        const Value next = scene.getProperty(ev.nodeId, "Value", mr);
        if (scene.hasProperty(ev.nodeId, "ValueChangedFcn")) {
            static constexpr keel::StringRef kNames[] = {"Value", "PreviousValue"};
            Value vals[2] = {next, prev};
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.ValueChangedData", "ValueChanged", src, kNames, vals, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "ValueChangedFcn", mr), evObj);
        }
        break;
    }
    case UiInteractionKind::SelectTab: {
        gfx::NodeId tgId = ev.nodeId;
        gfx::NodeId tabId = ev.index1;
        if (cls == gfx::ClassId::UiTab) {
            tabId = ev.nodeId;
            tgId = scene.parentOf(tabId);
        }
        if (tgId > 0 && scene.hasNode(tgId) && scene.classOf(tgId) == gfx::ClassId::UiTabGroup
            && scene.hasNode(tabId) && scene.parentOf(tabId) == tgId) {
            const Value tgSrc = scene.makeHandleValue(tgId, mr);
            const Value oldTab = scene.getProperty(tgId, "SelectedTab", mr);
            const Value newTab = scene.makeHandleValue(tabId, mr);
            scene.setProperty(tgId, "SelectedTab", newTab, mr);
            static constexpr keel::StringRef kNames[] = {"OldValue", "NewValue", "Selection", "PreviousSelection"};
            Value vals[4] = {oldTab, newTab, newTab, oldTab};
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.SelectionChangedData", "SelectionChanged", tgSrc, kNames, vals, mr);
            detail::invokeUiCallback(engine, tgId, scene.getProperty(tgId, "SelectionChangedFcn", mr), evObj);
        }
        break;
    }
    case UiInteractionKind::SelectTreeNode: {
        gfx::NodeId treeId = ev.nodeId;
        gfx::NodeId tnId = ev.index1;
        if (cls == gfx::ClassId::UiTreeNode) {
            tnId = ev.nodeId;
            treeId = scene.parentOf(tnId);
            while (treeId > 0 && scene.hasNode(treeId) && scene.classOf(treeId) == gfx::ClassId::UiTreeNode)
                treeId = scene.parentOf(treeId);
        }
        if (treeId > 0 && scene.hasNode(treeId)
            && (scene.classOf(treeId) == gfx::ClassId::UiTree || scene.classOf(treeId) == gfx::ClassId::UiCheckBoxTree)
            && scene.hasNode(tnId)) {
            const Value treeSrc = scene.makeHandleValue(treeId, mr);
            const Value oldSel = scene.getProperty(treeId, "SelectedNodes", mr);
            const Value newSel = scene.makeHandleValue(tnId, mr);
            scene.setProperty(treeId, "SelectedNodes", newSel, mr);
            static constexpr keel::StringRef kNames[] = {"OldValue", "NewValue", "Selection", "PreviousSelection"};
            Value vals[4] = {oldSel, newSel, newSel, oldSel};
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.SelectionChangedData", "SelectionChanged", treeSrc, kNames, vals, mr);
            detail::invokeUiCallback(engine, treeId, scene.getProperty(treeId, "SelectionChangedFcn", mr), evObj);
        }
        break;
    }
    case UiInteractionKind::SetTreeNodeExpanded: {
        gfx::NodeId treeId = ev.nodeId;
        gfx::NodeId tnId = ev.index1;
        if (cls == gfx::ClassId::UiTreeNode) {
            tnId = ev.nodeId;
            treeId = scene.parentOf(tnId);
            while (treeId > 0 && scene.hasNode(treeId) && scene.classOf(treeId) == gfx::ClassId::UiTreeNode)
                treeId = scene.parentOf(treeId);
        }
        if (treeId > 0 && scene.hasNode(treeId) && scene.hasNode(tnId)) {
            const Value treeSrc = scene.makeHandleValue(treeId, mr);
            gfx::setUiTreeNodeExpanded(scene, tnId, ev.boolVal);
            static constexpr keel::StringRef kNames[] = {"Node"};
            Value vals[1] = {scene.makeHandleValue(tnId, mr)};
            const Value evObj = detail::makeEventDataObject(
                ev.boolVal ? "matlab.ui.eventdata.NodeExpandedData" : "matlab.ui.eventdata.NodeCollapsedData",
                ev.boolVal ? "NodeExpanded" : "NodeCollapsed", treeSrc, kNames, vals, mr);
            if (scene.hasProperty(treeId, ev.boolVal ? "NodeExpandedFcn" : "NodeCollapsedFcn"))
                detail::invokeUiCallback(engine, treeId, scene.getProperty(treeId, ev.boolVal ? "NodeExpandedFcn" : "NodeCollapsedFcn", mr), evObj);
        }
        break;
    }
    case UiInteractionKind::ToggleTreeNodeCheck: {
        gfx::NodeId treeId = ev.nodeId;
        gfx::NodeId tnId = ev.index1;
        if (cls == gfx::ClassId::UiTreeNode) {
            tnId = ev.nodeId;
            treeId = scene.parentOf(tnId);
            while (treeId > 0 && scene.hasNode(treeId) && scene.classOf(treeId) == gfx::ClassId::UiTreeNode)
                treeId = scene.parentOf(treeId);
        }
        if (treeId > 0 && scene.hasNode(treeId) && scene.classOf(treeId) == gfx::ClassId::UiCheckBoxTree && scene.hasNode(tnId)) {
            const Value treeSrc = scene.makeHandleValue(treeId, mr);
            const Value prevChecked = scene.getProperty(treeId, "CheckedNodes", mr);
            keel::Array<gfx::NodeId> ids(mr);
            if (prevChecked.isObject()) {
                for (keel::usize i = 0; i < objects::count(prevChecked); ++i) {
                    keel::i32 hid = -1; bool inSc = false;
                    if (graphicsHandleAt(prevChecked, i, hid, inSc) && inSc && hid != tnId && scene.hasNode(hid))
                        ids.push_back(hid);
                }
            }
            if (ev.boolVal) ids.push_back(tnId);
            const Value nextChecked = ids.empty()
                ? objects::createArray("matlab.ui.container.TreeNode", Dims(0, 0), keel::Array<keel::Arc<ObjectState>>(mr), true, mr)
                : scene.makeHandleColumn(ids.as_ref(), mr);
            scene.setProperty(treeId, "CheckedNodes", nextChecked, mr);
            static constexpr keel::StringRef kNames[] = {"CheckedNodes", "PreviousCheckedNodes"};
            Value vals[2] = {nextChecked, prevChecked};
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.CheckedNodesChangedData", "CheckedNodesChanged", treeSrc, kNames, vals, mr);
            detail::invokeUiCallback(engine, treeId, scene.getProperty(treeId, "CheckedNodesChangedFcn", mr), evObj);
        }
        break;
    }
    case UiInteractionKind::EditTableCell: {
        if (cls == gfx::ClassId::UiTable && ev.row1 >= 1 && ev.col1 >= 1) {
            const Value oldData = scene.getProperty(ev.nodeId, "Data", mr);
            Value nextData, prevEl, newEl;
            keel::String errStr;
            if (mutateTableDataCell(oldData, keel::as<keel::usize>(ev.row1 - 1), keel::as<keel::usize>(ev.col1 - 1),
                                    Value::fromString(ev.textVal, mr), nextData, prevEl, newEl, errStr, mr)) {
                scene.setProperty(ev.nodeId, "Data", nextData, mr);
            }
            Value idxVec = Value::matrix(1, 2, ValueType::DOUBLE, mr);
            idxVec.dataMut<keel::f64>()[0] = keel::as<keel::f64>(ev.row1);
            idxVec.dataMut<keel::f64>()[1] = keel::as<keel::f64>(ev.col1);
            static constexpr keel::StringRef kNames[] = {"Indices", "DisplayIndices", "PreviousData", "EditData", "NewData", "Error"};
            Value vals[6] = {idxVec, idxVec, prevEl, Value::fromString(ev.textVal, mr), newEl, Value::fromString(errStr, mr)};
            const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.CellEditData", "CellEdit", src, kNames, vals, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "CellEditCallback", mr), evObj);
        }
        break;
    }
    case UiInteractionKind::SelectTableCells: {
        if (cls == gfx::ClassId::UiTable && ev.row1 >= 1 && ev.col1 >= 1) {
            const Value prevSel = scene.getProperty(ev.nodeId, "Selection", mr);
            Value idxVec = Value::matrix(1, 2, ValueType::DOUBLE, mr);
            idxVec.dataMut<keel::f64>()[0] = keel::as<keel::f64>(ev.row1);
            idxVec.dataMut<keel::f64>()[1] = keel::as<keel::f64>(ev.col1);
            scene.setProperty(ev.nodeId, "Selection", idxVec, mr);
            static constexpr keel::StringRef kCellNames[] = {"Indices", "DisplayIndices"};
            Value cvals[2] = {idxVec, idxVec};
            const Value cellEv = detail::makeEventDataObject("matlab.ui.eventdata.CellSelectionChangeData", "CellSelection", src, kCellNames, cvals, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "CellSelectionCallback", mr), cellEv);
            static constexpr keel::StringRef kSelNames[] = {"OldValue", "NewValue", "Selection", "PreviousSelection"};
            Value svals[4] = {prevSel, idxVec, idxVec, prevSel};
            const Value selEv = detail::makeEventDataObject("matlab.ui.eventdata.SelectionChangedData", "SelectionChanged", src, kSelNames, svals, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "SelectionChangedFcn", mr), selEv);
        }
        break;
    }
    case UiInteractionKind::MenuSelected: {
        const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.MenuSelectedData", "MenuSelected", src, {}, {}, mr);
        detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "MenuSelectedFcn", mr), evObj);
        break;
    }
    case UiInteractionKind::ToolClicked: {
        const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.ButtonPushedData", "Clicked", src, {}, {}, mr);
        detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "ClickedCallback", mr), evObj);
        break;
    }
    case UiInteractionKind::ImageClicked: {
        const Value evObj = detail::makeEventDataObject("matlab.ui.eventdata.ClickedData", "ImageClicked", src, {}, {}, mr);
        detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "ImageClickedFcn", mr), evObj);
        break;
    }
    case UiInteractionKind::HtmlEvent: {
        if (cls == gfx::ClassId::UiHtml) {
            const Value payload = ev.jsonVal.empty()
                ? Value::matrix(0u, 0u, ValueType::DOUBLE, mr)
                : decodeUiHtmlJson(ev.jsonVal.as_ref(), mr);
            static constexpr keel::StringRef kNames[] = {"HTMLEventName", "HTMLEventData"};
            Value vals[2] = {Value::fromString(ev.textVal, mr), payload};
            const Value evObj = detail::makeEventDataObject(
                "matlab.ui.eventdata.HTMLEventReceivedData", "HTMLEventReceived", src, kNames, vals, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "HTMLEventReceivedFcn", mr), evObj);
        }
        break;
    }
    case UiInteractionKind::HtmlDataChanged: {
        if (cls == gfx::ClassId::UiHtml) {
            const Value prevData = scene.getProperty(ev.nodeId, "Data", mr);
            const Value nextData = ev.jsonVal.empty()
                ? Value::matrix(0u, 0u, ValueType::DOUBLE, mr)
                : decodeUiHtmlJson(ev.jsonVal.as_ref(), mr);
            scene.setProperty(ev.nodeId, "Data", nextData, mr);
            static constexpr keel::StringRef kNames[] = {"Data", "PreviousData"};
            Value vals[2] = {nextData, prevData};
            const Value evObj = detail::makeEventDataObject(
                "matlab.ui.eventdata.DataChangedData", "DataChanged", src, kNames, vals, mr);
            detail::invokeUiCallback(engine, ev.nodeId, scene.getProperty(ev.nodeId, "DataChangedFcn", mr), evObj);
        }
        break;
    }
    default:
        break;
    }
}

} // namespace numkit::m_ui
