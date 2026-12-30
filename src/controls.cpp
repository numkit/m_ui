// src/controls.cpp
//
// Constructors for App Designer control components:
// uibutton, uilabel, uicheckbox, uiradiobutton, uiswitch, uislider,
// uispinner, uieditfield, uitextarea, uidropdown, uilistbox, uilamp.

#include "m_ui_internal.hpp"

#include <keel/format.h>
#include <numkit/value/error.hpp>

namespace numkit::m_ui::detail {

namespace {

Engine &engOf(CallContext &ctx) noexcept
{
    return *static_cast<Engine *>(ctx.engine);
}

bool hasStyleArgSlot(keel::ArrayRef<Value> args, keel::usize idx) noexcept
{
    if (idx >= args.size() || !args[idx].isText())
        return false;
    // Count remaining non-struct arguments to disambiguate `uibutton(p, 'state', ...)`
    // from `uibutton(p, 'Text', 'state')`.
    keel::usize remNonStruct = 0u;
    for (keel::usize i = idx; i < args.size(); ++i) {
        if (!args[i].isStruct())
            ++remNonStruct;
    }
    return (remNonStruct % 2u) == 1u;
}

template <gfx::ClassId Cls>
void makeSimpleControl(keel::ArrayRef<Value> args, keel::MutArrayRef<Value> outs,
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

void builtin_uibutton(keel::ArrayRef<Value> args, keel::usize,
                      keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();

    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);

    gfx::ClassId targetCls = gfx::ClassId::UiButton;
    if (hasStyleArgSlot(args, idx)) {
        const keel::String style = args[idx].toString();
        if (gfx::asciiEqualNoCase(style, "push")) {
            targetCls = gfx::ClassId::UiButton;
        } else if (gfx::asciiEqualNoCase(style, "state")) {
            targetCls = gfx::ClassId::UiStateButton;
        } else {
            throw Error("uibutton: style must be 'push' or 'state'.",
                        0, 0, "uibutton", "", "numkit:ui:InvalidButtonStyle");
        }
        ++idx;
    }

    const gfx::NodeId nid = gfx::createUiNode(scene, targetCls, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uibutton", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uiswitch(keel::ArrayRef<Value> args, keel::usize,
                      keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();

    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);

    gfx::ClassId targetCls = gfx::ClassId::UiSwitch;
    if (hasStyleArgSlot(args, idx)) {
        const keel::String style = args[idx].toString();
        if (gfx::asciiEqualNoCase(style, "slider")) {
            targetCls = gfx::ClassId::UiSwitch;
        } else if (gfx::asciiEqualNoCase(style, "toggle")) {
            targetCls = gfx::ClassId::UiToggleSwitch;
        } else if (gfx::asciiEqualNoCase(style, "rocker")) {
            targetCls = gfx::ClassId::UiRockerSwitch;
        } else {
            throw Error("uiswitch: style must be 'slider', 'toggle', or 'rocker'.",
                        0, 0, "uiswitch", "", "numkit:ui:InvalidSwitchStyle");
        }
        ++idx;
    }

    const gfx::NodeId nid = gfx::createUiNode(scene, targetCls, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uiswitch", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uislider(keel::ArrayRef<Value> args, keel::usize,
                      keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();

    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);

    gfx::ClassId targetCls = gfx::ClassId::UiSlider;
    if (hasStyleArgSlot(args, idx)) {
        const keel::String style = args[idx].toString();
        if (gfx::asciiEqualNoCase(style, "slider")) {
            targetCls = gfx::ClassId::UiSlider;
        } else if (gfx::asciiEqualNoCase(style, "range")) {
            targetCls = gfx::ClassId::UiRangeSlider;
        } else {
            throw Error("uislider: style must be 'slider' or 'range'.",
                        0, 0, "uislider", "", "numkit:ui:InvalidSliderStyle");
        }
        ++idx;
    }

    const gfx::NodeId nid = gfx::createUiNode(scene, targetCls, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uislider", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uieditfield(keel::ArrayRef<Value> args, keel::usize,
                         keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();

    keel::usize idx = 0u;
    const gfx::NodeId parentId = parseOptionalParentArg(scene, args, idx);

    gfx::ClassId targetCls = gfx::ClassId::UiEditField;
    if (hasStyleArgSlot(args, idx)) {
        const keel::String style = args[idx].toString();
        if (gfx::asciiEqualNoCase(style, "text")) {
            targetCls = gfx::ClassId::UiEditField;
        } else if (gfx::asciiEqualNoCase(style, "numeric")) {
            targetCls = gfx::ClassId::UiNumericEditField;
        } else {
            throw Error("uieditfield: style must be 'text' or 'numeric'.",
                        0, 0, "uieditfield", "", "numkit:ui:InvalidEditFieldStyle");
        }
        ++idx;
    }

    const gfx::NodeId nid = gfx::createUiNode(scene, targetCls, parentId);
    applyUiNameValueArgs(scene, nid, args, idx, "uieditfield", mr);
    fireCreateFcnIfPresent(engine, nid);
    outs[0] = scene.makeHandleValue(nid, mr);
}

void builtin_uilabel(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleControl<gfx::ClassId::UiLabel>(args, outs, ctx, "uilabel");
}

void builtin_uicheckbox(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleControl<gfx::ClassId::UiCheckBox>(args, outs, ctx, "uicheckbox");
}

void builtin_uiradiobutton(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleControl<gfx::ClassId::UiRadioButton>(args, outs, ctx, "uiradiobutton");
}

void builtin_uispinner(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleControl<gfx::ClassId::UiSpinner>(args, outs, ctx, "uispinner");
}

void builtin_uitextarea(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleControl<gfx::ClassId::UiTextArea>(args, outs, ctx, "uitextarea");
}

void builtin_uidropdown(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleControl<gfx::ClassId::UiDropDown>(args, outs, ctx, "uidropdown");
}

void builtin_uilistbox(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleControl<gfx::ClassId::UiListBox>(args, outs, ctx, "uilistbox");
}

void builtin_uilamp(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleControl<gfx::ClassId::UiLamp>(args, outs, ctx, "uilamp");
}

void builtin_uitogglebutton(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleControl<gfx::ClassId::UiToggleButton>(args, outs, ctx, "uitogglebutton");
}

void builtin_uihyperlink(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleControl<gfx::ClassId::UiHyperlink>(args, outs, ctx, "uihyperlink");
}

void builtin_uihtml(keel::ArrayRef<Value> args, keel::usize, keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    makeSimpleControl<gfx::ClassId::UiHtml>(args, outs, ctx, "uihtml");
}

} // namespace

void registerUiControlBuiltins(Engine &engine)
{
    static constexpr BuiltinEntry kEntries[] = {
        {"uibutton",       &builtin_uibutton,       1},
        {"uitogglebutton", &builtin_uitogglebutton, 1},
        {"uilabel",        &builtin_uilabel,        1},
        {"uihyperlink",    &builtin_uihyperlink,    1},
        {"uihtml",         &builtin_uihtml,         1},
        {"uicheckbox",     &builtin_uicheckbox,     1},
        {"uiradiobutton",  &builtin_uiradiobutton,  1},
        {"uiswitch",       &builtin_uiswitch,       1},
        {"uislider",       &builtin_uislider,       1},
        {"uispinner",      &builtin_uispinner,      1},
        {"uieditfield",    &builtin_uieditfield,    1},
        {"uitextarea",     &builtin_uitextarea,     1},
        {"uidropdown",     &builtin_uidropdown,     1},
        {"uilistbox",      &builtin_uilistbox,      1},
        {"uilamp",         &builtin_uilamp,         1},
    };
    engine.registerFunctions(kEntries);
}

} // namespace numkit::m_ui::detail
