// src/containers.cpp
//
// Constructors for App Designer window and container components:
// uifigure, uigridlayout, uipanel, uitabgroup, uitab, uibuttongroup, uiaxes.

#include "m_ui_internal.hpp"

#include <keel/arena.h>
#include <keel/format.h>
#include <keel/math.h>
#include <numkit/value/coercions.hpp>
#include <numkit/value/error.hpp>
#include <numkit/value/object.hpp>
#include <numkit/value/struct_ops.hpp>

namespace numkit::m_ui::detail {

gfx::NodeId parseOptionalParentArg(
    const gfx::GraphicsScene &scene,
    keel::ArrayRef<Value> args,
    keel::usize &ioIdx
) noexcept
{
    if (ioIdx < args.size() && args[ioIdx].isObject() && objects::count(args[ioIdx]) == 1u) {
        keel::i32 hid = -1;
        bool inSc = false;
        if (graphicsHandleAt(args[ioIdx], 0u, hid, inSc) && inSc && scene.hasNode(hid)) {
            ++ioIdx;
            return hid;
        }
    }
    return gfx::kInvalidNodeId;
}

void applyUiNameValueArgs(
    gfx::GraphicsScene &scene,
    gfx::NodeId nodeId,
    keel::ArrayRef<Value> args,
    keel::usize startIdx,
    keel::StringRef caller,
    keel::Allocator *mr
)
{
    // First pass: if 'Parent' is passed via Name-Value, apply Parent first so
    // Layout and parent-dependent properties resolve against the final parent!
    for (keel::usize i = startIdx; i < args.size();) {
        if (args[i].isStruct()) {
            if (structs::hasField(args[i], "Parent"))
                scene.setProperty(nodeId, "Parent", structs::field(args[i], "Parent"), mr);
            ++i;
            continue;
        }
        if (i + 1u >= args.size()) {
            auto msg = keel::format("{}: Name-Value arguments must appear in pairs.", caller);
            throw Error(msg.c_str(), 0, 0, caller, "", "numkit:ui:InvalidNameValue");
        }
        if (!args[i].isText()) {
            auto msg = keel::format("{}: property name must be text.", caller);
            throw Error(msg.c_str(), 0, 0, caller, "", "numkit:ui:InvalidPropName");
        }
        if (gfx::asciiEqualNoCase(args[i].toString(), "Parent"))
            scene.setProperty(nodeId, "Parent", args[i + 1u], mr);
        i += 2u;
    }

    // Second pass: apply all remaining properties in order.
    for (keel::usize i = startIdx; i < args.size();) {
        if (args[i].isStruct()) {
            const auto fields = structs::fieldNamesInOrder(args[i], mr);
            for (keel::usize k = 0; k < fields.size(); ++k) {
                if (!gfx::asciiEqualNoCase(fields[k], "Parent"))
                    scene.setProperty(nodeId, fields[k], structs::field(args[i], fields[k]), mr);
            }
            ++i;
            continue;
        }
        const keel::String pname = args[i].toString();
        if (!gfx::asciiEqualNoCase(pname, "Parent"))
            scene.setProperty(nodeId, pname, args[i + 1u], mr);
        i += 2u;
    }
}

void fireCreateFcnIfPresent(Engine &engine, gfx::NodeId nodeId)
{
    auto &scene = gfx::scene(engine);
    if (!scene.hasNode(nodeId) || !scene.hasProperty(nodeId, "CreateFcn"))
        return;
    keel::Allocator *mr = engine.allocator();
    const Value cb = scene.getProperty(nodeId, "CreateFcn", mr);
    if (cb.isEmpty() || (cb.isText() && cb.toString().empty()))
        return;
    const Value src = scene.makeHandleValue(nodeId, mr);
    const Value ev = makeEventDataObject("matlab.ui.eventdata.ButtonPushedData", "Create", src, {}, {}, mr);
    invokeUiCallback(engine, nodeId, cb, ev);
}

namespace {

Engine &engOf(CallContext &ctx) noexcept
{
    return *static_cast<Engine *>(ctx.engine);
}

void builtin_uifigure(keel::ArrayRef<Value> args, keel::usize,
                      keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    const gfx::NodeId fid = gfx::createUiFigure(scene);
    applyUiNameValueArgs(scene, fid, args, 0u, "uifigure", mr);
    scene.raiseFigure(fid);
    fireCreateFcnIfPresent(engine, fid);
    outs[0] = scene.makeHandleValue(fid, mr);
}

void builtin_uigridlayout(keel::ArrayRef<Value> args, keel::usize,
                          keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();

    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);

    bool hasSz = false;
    keel::i32 rows = 2;
    keel::i32 cols = 2;
    if (idx < args.size() && args[idx].isNumeric() && !args[idx].isComplex()) {
        if (args[idx].numel() != 2u) {
            throw Error("uigridlayout: grid size must be a 2-element [rows cols] positive integer vector.",
                        0, 0, "uigridlayout", "", "numkit:ui:InvalidGridSize");
        }
        keel::ArenaTemp scratch = keel::get_scratch(mr);
        const keel::ArrayRef<keel::f64> dv = coerce::viewDouble(args[idx], scratch);
        if (!keel::is_finite(dv[0]) || !keel::is_finite(dv[1]) || dv[0] < 1.0 || dv[1] < 1.0
            || keel::floor(dv[0]) != dv[0] || keel::floor(dv[1]) != dv[1]) {
            throw Error("uigridlayout: [rows cols] must contain positive integers >= 1.",
                        0, 0, "uigridlayout", "", "numkit:ui:InvalidGridSize");
        }
        rows = keel::as<keel::i32>(dv[0]);
        cols = keel::as<keel::i32>(dv[1]);
        hasSz = true;
        ++idx;
    }

    const gfx::NodeId gid = gfx::createUiNode(scene, gfx::ClassId::UiGridLayout, parentId);
    if (hasSz)
        gfx::initUiGridDimensions(scene, gid, rows, cols);
    applyUiNameValueArgs(scene, gid, args, idx, "uigridlayout", mr);
    fireCreateFcnIfPresent(engine, gid);
    outs[0] = scene.makeHandleValue(gid, mr);
}

template <gfx::ClassId Cls>
void makeSimpleUiContainer(keel::ArrayRef<Value> args, keel::MutArrayRef<Value> outs,
                           CallContext &ctx, keel::StringRef fnName)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);
    const gfx::NodeId nid = gfx::createUiNode(scene, Cls, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, fnName, mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uipanel(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleUiContainer<gfx::ClassId::UiPanel>(args, outs, ctx, "uipanel");
}

void builtin_uitabgroup(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleUiContainer<gfx::ClassId::UiTabGroup>(args, outs, ctx, "uitabgroup");
}

void builtin_uitab(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleUiContainer<gfx::ClassId::UiTab>(args, outs, ctx, "uitab");
}

void builtin_uibuttongroup(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleUiContainer<gfx::ClassId::UiButtonGroup>(args, outs, ctx, "uibuttongroup");
}

void builtin_uiaxes(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);
    const gfx::NodeId axId = gfx::createUiAxes(scene, parentId);
    applyUiNameValueArgs(scene, axId, args, idx, "uiaxes", mr);
    fireCreateFcnIfPresent(engine, axId);
    outs[0] = scene.makeHandleValue(axId, mr);
}

} // namespace

void registerUiContainerBuiltins(Engine &engine)
{
    static constexpr BuiltinEntry kEntries[] = {
        {"uifigure",      &builtin_uifigure,      1},
        {"uigridlayout",  &builtin_uigridlayout,  1},
        {"uipanel",       &builtin_uipanel,       1},
        {"uitabgroup",    &builtin_uitabgroup,    1},
        {"uitab",         &builtin_uitab,         1},
        {"uibuttongroup", &builtin_uibuttongroup, 1},
        {"uiaxes",        &builtin_uiaxes,        1},
    };
    engine.registerFunctions(kEntries);
}

} // namespace numkit::m_ui::detail
