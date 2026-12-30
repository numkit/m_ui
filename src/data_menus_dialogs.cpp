// src/data_menus_dialogs.cpp
//
// Constructors and control-flow builtins for data views, trees, menus,
// toolbars, modal dialogs, cooperative uiwait/uiresume, and exportapp.

#include "m_ui_internal.hpp"

#include <keel/format.h>
#include <keel/math.h>
#include <keel/time.h>
#include <keel/utf8.h>
#include <numkit/value/argcheck.hpp>
#include <numkit/value/cell_ops.hpp>
#include <numkit/value/error.hpp>
#include <numkit/value/object.hpp>
#include <numkit/value/string_ops.hpp>

namespace numkit::m_ui::detail {

namespace {

Engine &engOf(CallContext &ctx) noexcept
{
    return *static_cast<Engine *>(ctx.engine);
}

bool hasStyleSlot(keel::ArrayRef<Value> args, keel::usize idx) noexcept
{
    if (idx >= args.size() || !args[idx].isText())
        return false;
    keel::usize remNonStruct = 0u;
    for (keel::usize i = idx; i < args.size(); ++i) {
        if (!args[i].isStruct())
            ++remNonStruct;
    }
    return (remNonStruct % 2u) == 1u;
}

keel::String flattenDialogText(const Value &v)
{
    if (v.isCell()) {
        keel::String out;
        for (keel::usize i = 0; i < v.numel(); ++i) {
            if (i > 0) out.push_back('\n');
            out.append(cells::at(v, i).toString().as_ref());
        }
        return out;
    }
    if (v.isString() && v.numel() > 1) {
        keel::String out;
        for (keel::usize i = 0; i < v.numel(); ++i) {
            if (i > 0) out.push_back('\n');
            if (!strings::isMissing(v, i))
                out.append(strings::elemRef(v, i));
        }
        return out;
    }
    return v.toString();
}

void setTreeExpandedRecursive(gfx::GraphicsScene &scene, gfx::NodeId id, bool expanded, bool recursive)
{
    if (!scene.hasNode(id))
        return;
    const gfx::ClassId cls = scene.classOf(id);
    if (cls == gfx::ClassId::UiTreeNode)
        gfx::setUiTreeNodeExpanded(scene, id, expanded);
    if (cls == gfx::ClassId::UiTree || cls == gfx::ClassId::UiCheckBoxTree || recursive) {
        const auto ch = scene.childIds(id);
        for (keel::usize i = 0; i < ch.size(); ++i) {
            if (cls == gfx::ClassId::UiTree || cls == gfx::ClassId::UiCheckBoxTree) {
                gfx::setUiTreeNodeExpanded(scene, ch[i], expanded);
                if (recursive)
                    setTreeExpandedRecursive(scene, ch[i], expanded, true);
            } else {
                setTreeExpandedRecursive(scene, ch[i], expanded, true);
            }
        }
    }
}

void builtin_uiimage(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);
    const gfx::NodeId nid = gfx::createUiNode(scene, gfx::ClassId::UiImage, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uiimage", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uitable(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);
    const gfx::NodeId nid = gfx::createUiNode(scene, gfx::ClassId::UiTable, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uitable", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uitree(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);

    gfx::ClassId targetCls = gfx::ClassId::UiTree;
    if (hasStyleSlot(args, idx)) {
        const keel::String style = args[idx].toString();
        if (gfx::asciiEqualNoCase(style, "tree")) {
            targetCls = gfx::ClassId::UiTree;
        } else if (gfx::asciiEqualNoCase(style, "checkbox")) {
            targetCls = gfx::ClassId::UiCheckBoxTree;
        } else {
            throw Error("uitree: style must be 'tree' or 'checkbox'.",
                        0, 0, "uitree", "", "numkit:ui:InvalidTreeStyle");
        }
        ++idx;
    }

    const gfx::NodeId nid = gfx::createUiNode(scene, targetCls, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uitree", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uitreenode(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);
    const gfx::NodeId nid = gfx::createUiNode(scene, gfx::ClassId::UiTreeNode, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uitreenode", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_expand(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    argcheck::checkNargin(args.size(), 1u, 2u, "expand");
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    const gfx::NodeId id = graphicsHandleIdOf(args[0]);
    if (id <= 0 || !scene.hasNode(id))
        throw Error("expand: first argument must be a Tree or TreeNode.", 0, 0, "expand", "", "numkit:ui:InvalidTreeHandle");
    bool all = false;
    if (args.size() == 2u) {
        if (!args[1].isText() || !gfx::asciiEqualNoCase(args[1].toString(), "all"))
            throw Error("expand: second argument must be 'all'.", 0, 0, "expand", "", "numkit:ui:InvalidExpandOption");
        all = true;
    }
    setTreeExpandedRecursive(scene, id, true, all);
    if (!outs.empty()) outs[0] = Value();
}

void builtin_collapse(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    argcheck::checkNargin(args.size(), 1u, 2u, "collapse");
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    const gfx::NodeId id = graphicsHandleIdOf(args[0]);
    if (id <= 0 || !scene.hasNode(id))
        throw Error("collapse: first argument must be a Tree or TreeNode.", 0, 0, "collapse", "", "numkit:ui:InvalidTreeHandle");
    bool all = false;
    if (args.size() == 2u) {
        if (!args[1].isText() || !gfx::asciiEqualNoCase(args[1].toString(), "all"))
            throw Error("collapse: second argument must be 'all'.", 0, 0, "collapse", "", "numkit:ui:InvalidCollapseOption");
        all = true;
    }
    setTreeExpandedRecursive(scene, id, false, all);
    if (!outs.empty()) outs[0] = Value();
}

void builtin_uimenu(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);
    const gfx::NodeId nid = gfx::createUiNode(scene, gfx::ClassId::UiMenu, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uimenu", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uicontextmenu(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);
    const gfx::NodeId nid = gfx::createUiNode(scene, gfx::ClassId::UiContextMenu, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uicontextmenu", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uitoolbar(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);
    const gfx::NodeId nid = gfx::createUiNode(scene, gfx::ClassId::UiToolbar, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uitoolbar", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uipushtool(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);
    const gfx::NodeId nid = gfx::createUiNode(scene, gfx::ClassId::UiPushTool, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uipushtool", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uitoggletool(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);
    const gfx::NodeId nid = gfx::createUiNode(scene, gfx::ClassId::UiToggleTool, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uitoggletool", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uialert(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    if (args.size() < 2u)
        throw Error("uialert: requires at least (fig, message).", 0, 0, "uialert", "", "numkit:ui:TooFewInputs");
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    const gfx::NodeId fid = graphicsHandleIdOf(args[0]);
    if (fid <= 0 || !scene.hasNode(fid) || scene.classOf(fid) != gfx::ClassId::Figure)
        throw Error("uialert: first argument must be a valid Figure handle.", 0, 0, "uialert", "", "numkit:ui:InvalidFigure");

    UiModalDialogState dlg;
    auto &sess = ensureSession(engine);
    dlg.dialogId = sess.nextDialogId++;
    dlg.figId = fid;
    dlg.kind = UiModalKind::Alert;
    dlg.message = flattenDialogText(args[1]);
    dlg.icon = keel::String::from("error");
    dlg.options.push_back(keel::String::from("OK"));
    dlg.defaultOption = 1;
    dlg.cancelOption = 1;

    keel::usize idx = 2u;
    if (idx < args.size() && ((args.size() - idx) % 2u) == 1u) {
        dlg.title = flattenDialogText(args[idx]);
        ++idx;
    }
    while (idx + 1u < args.size()) {
        const keel::String k = args[idx].toString();
        const Value &v = args[idx + 1u];
        if (gfx::asciiEqualNoCase(k, "Icon")) dlg.icon = v.toString();
        else if (gfx::asciiEqualNoCase(k, "Modal")) dlg.modal = v.toBool();
        else if (gfx::asciiEqualNoCase(k, "CloseFcn")) dlg.closeFcn = v;
        idx += 2u;
    }

    sess.dialogs.push_back(keel::move(dlg));
    ++sess.dialogGeneration;
    engine.notifyDrawnow(sys::DrawnowMode::Full, true);
    if (!outs.empty()) outs[0] = Value();
}

void builtin_uiconfirm(keel::ArrayRef<Value> args, keel::usize nargout,
                       keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    if (args.size() < 2u)
        throw Error("uiconfirm: requires at least (fig, message).", 0, 0, "uiconfirm", "", "numkit:ui:TooFewInputs");
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    const gfx::NodeId fid = graphicsHandleIdOf(args[0]);
    if (fid <= 0 || !scene.hasNode(fid) || scene.classOf(fid) != gfx::ClassId::Figure)
        throw Error("uiconfirm: first argument must be a valid Figure handle.", 0, 0, "uiconfirm", "", "numkit:ui:InvalidFigure");

    UiModalDialogState dlg;
    auto &sess = ensureSession(engine);
    const keel::u64 dlgId = sess.nextDialogId++;
    dlg.dialogId = dlgId;
    dlg.figId = fid;
    dlg.kind = UiModalKind::Confirm;
    dlg.message = flattenDialogText(args[1]);
    dlg.icon = keel::String::from("question");
    dlg.options.push_back(keel::String::from("OK"));
    dlg.options.push_back(keel::String::from("Cancel"));
    dlg.defaultOption = 1;
    dlg.cancelOption = 2;

    keel::usize idx = 2u;
    if (idx < args.size() && ((args.size() - idx) % 2u) == 1u) {
        dlg.title = flattenDialogText(args[idx]);
        ++idx;
    }
    while (idx + 1u < args.size()) {
        const keel::String k = args[idx].toString();
        const Value &v = args[idx + 1u];
        if (gfx::asciiEqualNoCase(k, "Icon")) dlg.icon = v.toString();
        else if (gfx::asciiEqualNoCase(k, "CloseFcn")) dlg.closeFcn = v;
        else if (gfx::asciiEqualNoCase(k, "Options")) {
            dlg.options.clear();
            if (v.isCell()) {
                for (keel::usize i = 0; i < v.numel(); ++i)
                    dlg.options.push_back(cells::at(v, i).toString());
            } else if (v.isString()) {
                for (keel::usize i = 0; i < v.numel(); ++i)
                    dlg.options.push_back(keel::String::from(strings::elemRef(v, i)));
            }
        } else if (gfx::asciiEqualNoCase(k, "DefaultOption")) {
            if (v.isNumeric() && v.numel() == 1)
                dlg.defaultOption = keel::as<keel::i32>(v.toScalar());
            else if (v.isText()) {
                const keel::String t = v.toString();
                for (keel::usize i = 0; i < dlg.options.size(); ++i)
                    if (dlg.options[i] == t) dlg.defaultOption = keel::as<keel::i32>(i + 1u);
            }
        } else if (gfx::asciiEqualNoCase(k, "CancelOption")) {
            if (v.isNumeric() && v.numel() == 1)
                dlg.cancelOption = keel::as<keel::i32>(v.toScalar());
            else if (v.isText()) {
                const keel::String t = v.toString();
                for (keel::usize i = 0; i < dlg.options.size(); ++i)
                    if (dlg.options[i] == t) dlg.cancelOption = keel::as<keel::i32>(i + 1u);
            }
        }
        idx += 2u;
    }

    const keel::String defText = (dlg.defaultOption >= 1 && keel::as<keel::usize>(dlg.defaultOption) <= dlg.options.size())
        ? dlg.options[keel::as<keel::usize>(dlg.defaultOption - 1)].clone()
        : keel::String::from("OK");

    sess.dialogs.push_back(keel::move(dlg));
    ++sess.dialogGeneration;
    engine.notifyDrawnow(sys::DrawnowMode::Full, true);

    if (nargout == 0u) {
        if (!outs.empty()) outs[0] = Value();
        return;
    }

    if (sess.waitPump) {
        while (scene.hasNode(fid)) {
            engine.checkCancelled();
            if (const ActiveConfirmResult *cr = sess.confirmResults.get(dlgId); cr && cr->resolved) {
                keel::String ans = cr->selectedOption.clone();
                sess.confirmResults.remove(dlgId);
                outs[0] = Value::fromString(ans, mr);
                return;
            }
            if (!sess.waitPump(engine, fid, dlgId, 0u))
                break;
        }
    }
    if (const ActiveConfirmResult *cr = sess.confirmResults.get(dlgId); cr && cr->resolved) {
        keel::String ans = cr->selectedOption.clone();
        sess.confirmResults.remove(dlgId);
        outs[0] = Value::fromString(ans, mr);
        return;
    }
    // Non-interactive fallback resolves immediately to DefaultOption and cleans dialog entry.
    for (keel::usize i = 0; i < sess.dialogs.size(); ++i) {
        if (sess.dialogs[i].dialogId == dlgId) {
            sess.dialogs.erase(i);
            ++sess.dialogGeneration;
            break;
        }
    }
    outs[0] = Value::fromString(defText, mr);
}

void builtin_uiprogressdlg(keel::ArrayRef<Value> args, keel::usize,
                           keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    if (args.empty())
        throw Error("uiprogressdlg: first argument must be a Figure handle.", 0, 0, "uiprogressdlg", "", "numkit:ui:TooFewInputs");
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    const gfx::NodeId fid = graphicsHandleIdOf(args[0]);
    if (fid <= 0 || !scene.hasNode(fid) || scene.classOf(fid) != gfx::ClassId::Figure)
        throw Error("uiprogressdlg: first argument must be a valid Figure handle.", 0, 0, "uiprogressdlg", "", "numkit:ui:InvalidFigure");

    const gfx::NodeId pid = gfx::createUiNode(scene, gfx::ClassId::UiProgressDialog, fid);
    applyUiNameValueArgs(scene, pid, args, 1u, "uiprogressdlg", mr);

    auto &sess = ensureSession(engine);
    UiModalDialogState dlg;
    dlg.dialogId = sess.nextDialogId++;
    dlg.figId = fid;
    dlg.kind = UiModalKind::Progress;
    dlg.progressNodeId = pid;
    sess.dialogs.push_back(keel::move(dlg));
    ++sess.dialogGeneration;
    engine.notifyDrawnow(sys::DrawnowMode::Full, true);

    outs[0] = scene.makeHandleValue(pid, mr);
}

void builtin_uiwait(keel::ArrayRef<Value> args, keel::usize,
                    keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    argcheck::checkNargin(args.size(), 0u, 2u, "uiwait");
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    gfx::NodeId fid = scene.currentFigureId();
    if (!args.empty() && !args[0].isEmpty()) {
        fid = graphicsHandleIdOf(args[0]);
        if (fid <= 0 || !scene.hasNode(fid) || scene.classOf(fid) != gfx::ClassId::Figure)
            throw Error("uiwait: first argument must be a valid Figure handle.", 0, 0, "uiwait", "", "numkit:ui:InvalidFigure");
    }
    if (fid <= 0 || !scene.hasNode(fid)) {
        if (!outs.empty()) outs[0] = Value();
        return;
    }
    keel::u64 timeoutMs = 0u;
    if (args.size() >= 2u && args[1].isNumeric() && args[1].numel() == 1u) {
        const keel::f64 sec = args[1].toScalar();
        if (keel::is_finite(sec) && sec > 0.0)
            timeoutMs = keel::as<keel::u64>(keel::ceil(sec * 1000.0));
    }

    auto &sess = ensureSession(engine);
    sess.waitingFigures.put(fid, true);
    engine.notifyDrawnow(sys::DrawnowMode::Full, true);

    if (sess.waitPump) {
        const keel::u64 startMs = keel::monotonic_ms();
        while (scene.hasNode(fid)) {
            engine.checkCancelled();
            const bool *stillWaiting = sess.waitingFigures.get(fid);
            if (!stillWaiting || !(*stillWaiting))
                break;
            keel::u64 remMs = 0u;
            if (timeoutMs > 0u) {
                const keel::u64 elapsedMs = keel::monotonic_ms() - startMs;
                if (elapsedMs >= timeoutMs)
                    break;
                remMs = timeoutMs - elapsedMs;
            }
            if (!sess.waitPump(engine, fid, 0u, remMs))
                break;
        }
    }
    sess.waitingFigures.remove(fid);
    if (!outs.empty()) outs[0] = Value();
}

void builtin_uiresume(keel::ArrayRef<Value> args, keel::usize,
                      keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    argcheck::checkNargin(args.size(), 0u, 1u, "uiresume");
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    gfx::NodeId fid = scene.currentFigureId();
    if (!args.empty() && !args[0].isEmpty())
        fid = graphicsHandleIdOf(args[0]);
    if (fid > 0)
        ensureSession(engine).waitingFigures.remove(fid);
    if (!outs.empty()) outs[0] = Value();
}

void builtin_closereq(keel::ArrayRef<Value>, keel::usize,
                      keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    auto &sess = ensureSession(engine);
    gfx::NodeId targetFig = gfx::kInvalidNodeId;
    if (!sess.callbackObjStack.empty())
        targetFig = scene.containingFigure(sess.callbackObjStack.back());
    if (targetFig == gfx::kInvalidNodeId)
        targetFig = scene.currentFigureId();
    if (targetFig > 0 && scene.hasNode(targetFig)) {
        sess.waitingFigures.remove(targetFig);
        scene.closeFigure(targetFig, /*force=*/true);
    }
    if (!outs.empty()) outs[0] = Value();
}

void builtin_gcbo(keel::ArrayRef<Value> args, keel::usize,
                  keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    argcheck::checkNargin(args.size(), 0u, 0u, "gcbo");
    Engine &engine = engOf(ctx);
    const auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    const auto *sess = findSession(engine);
    if (sess && !sess->callbackObjStack.empty()) {
        const gfx::NodeId cid = sess->callbackObjStack.back();
        if (scene.hasNode(cid)) {
            outs[0] = scene.makeHandleValue(cid, mr);
            if (outs.size() >= 2u) {
                const gfx::NodeId fid = scene.containingFigure(cid);
                outs[1] = (fid > 0 && scene.hasNode(fid)) ? scene.makeHandleValue(fid, mr) : scene.makeEmptyPlaceholder(mr);
            }
            return;
        }
    }
    outs[0] = scene.makeEmptyPlaceholder(mr);
    if (outs.size() >= 2u)
        outs[1] = scene.makeEmptyPlaceholder(mr);
}

void builtin_gcbf(keel::ArrayRef<Value> args, keel::usize,
                  keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    argcheck::checkNargin(args.size(), 0u, 0u, "gcbf");
    Engine &engine = engOf(ctx);
    const auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    const auto *sess = findSession(engine);
    if (sess && !sess->callbackObjStack.empty()) {
        const gfx::NodeId fid = scene.containingFigure(sess->callbackObjStack.back());
        if (fid > 0 && scene.hasNode(fid)) {
            outs[0] = scene.makeHandleValue(fid, mr);
            return;
        }
    }
    outs[0] = scene.makeEmptyPlaceholder(mr);
}

void builtin_exportapp(keel::ArrayRef<Value> args, keel::usize,
                       keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    argcheck::checkNargin(args.size(), 2u, 4u, "exportapp");
    Engine &engine = engOf(ctx);
    const auto &scene = gfx::scene(engine);
    const gfx::NodeId fid = graphicsHandleIdOf(args[0]);
    if (fid <= 0 || !scene.hasNode(fid) || scene.classOf(fid) != gfx::ClassId::Figure) {
        throw Error("exportapp: first argument must be a valid Figure handle.",
                    0, 0, "exportapp", "", "numkit:ui:InvalidFigure");
    }
    if (!args[1].isText() || args[1].toString().empty()) {
        throw Error("exportapp: second argument must be a non-empty filename.",
                    0, 0, "exportapp", "", "numkit:ui:InvalidFilename");
    }
    keel::i32 dpi = 144;
    if (args.size() == 4u && args[2].isText() &&
        keel::ascii_equals_ignore_case(args[2].toString().as_ref(), "Resolution") &&
        args[3].isNumeric() && args[3].numel() == 1u) {
        const keel::f64 rawDpi = args[3].toScalar();
        if (keel::is_finite(rawDpi) && rawDpi >= 36.0 && rawDpi <= 600.0) {
            dpi = keel::as<keel::i32>(keel::round_i64(rawDpi));
        }
    } else if (args.size() != 2u) {
        throw Error("exportapp: expected exportapp(fig, filename) or exportapp(fig, filename, 'Resolution', dpi).",
                    0, 0, "exportapp", "", "numkit:ui:InvalidArgs");
    }
    const auto resolved = engine.resolvePath(args[1].toString());
    auto &sess = ensureSession(engine);
    if (static_cast<bool>(sess.exportHook) && sess.exportHook(engine, fid, resolved.path.as_ref(), dpi)) {
        if (!outs.empty()) outs[0] = Value();
        return;
    }
    // Fallback to graphics exportgraphics if no GuiKit UI host exporter is attached.
    if (const ExternalFunc *eg = engine.findExternal("exportgraphics")) {
        Value egArgs[2] = {args[0], args[1]};
        Value egOut[1];
        CallContext subCtx{&engine, ctx.env};
        (*eg)(keel::ArrayRef<Value>(egArgs, 2u), 0u, keel::MutArrayRef<Value>(egOut, 1u), subCtx);
        if (!outs.empty()) outs[0] = Value();
        return;
    }
    throw Error("exportapp: UI renderer export hook is not available.",
                0, 0, "exportapp", "", "numkit:ui:ExportUnavailable");
}

} // namespace

void registerUiDataMenuDialogBuiltins(Engine &engine)
{
    static constexpr BuiltinEntry kEntries[] = {
        {"uiimage",       &builtin_uiimage,       1},
        {"uitable",       &builtin_uitable,       1},
        {"uitree",        &builtin_uitree,        1},
        {"uitreenode",    &builtin_uitreenode,    1},
        {"expand",        &builtin_expand,        0},
        {"collapse",      &builtin_collapse,      0},
        {"uimenu",        &builtin_uimenu,        1},
        {"uicontextmenu", &builtin_uicontextmenu, 1},
        {"uitoolbar",     &builtin_uitoolbar,     1},
        {"uipushtool",    &builtin_uipushtool,    1},
        {"uitoggletool",  &builtin_uitoggletool,  1},
        {"uialert",       &builtin_uialert,       0},
        {"uiconfirm",     &builtin_uiconfirm,     1},
        {"uiprogressdlg", &builtin_uiprogressdlg, 1},
        {"uiwait",        &builtin_uiwait,        0},
        {"uiresume",      &builtin_uiresume,      0},
        {"closereq",      &builtin_closereq,      0},
        {"gcbo",          &builtin_gcbo,          2},
        {"gcbf",          &builtin_gcbf,          1},
        {"exportapp",     &builtin_exportapp,     0},
    };
    engine.registerFunctions(kEntries);
}

} // namespace numkit::m_ui::detail
