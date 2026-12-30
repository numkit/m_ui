// src/events.cpp
//
// Typed `matlab.ui.eventdata.*` BuiltinClasses and unified callback dispatcher
// (`@fn`, `{@fn, extra...}`, char expression, Interruptible/BusyAction queue).

#include "m_ui_internal.hpp"

#include <keel/format.h>
#include <numkit/value/cell_ops.hpp>
#include <numkit/value/error.hpp>
#include <numkit/value/object.hpp>

namespace numkit::m_ui {

UiModalDialogState UiModalDialogState::clone() const
{
    UiModalDialogState out;
    out.dialogId = dialogId;
    out.figId = figId;
    out.kind = kind;
    out.progressNodeId = progressNodeId;
    out.title = title.clone();
    out.message = message.clone();
    out.icon = icon.clone();
    out.options.reserve(options.size());
    for (keel::usize i = 0; i < options.size(); ++i)
        out.options.push_back(options[i].clone());
    out.defaultOption = defaultOption;
    out.cancelOption = cancelOption;
    out.modal = modal;
    out.closeFcn = closeFcn;
    return out;
}

UiInteractionEvent UiInteractionEvent::clone() const
{
    UiInteractionEvent out;
    out.kind = kind;
    out.figId = figId;
    out.nodeId = nodeId;
    out.dialogId = dialogId;
    out.boolVal = boolVal;
    out.index1 = index1;
    out.row1 = row1;
    out.col1 = col1;
    out.scalarVal = scalarVal;
    out.scalarVal2 = scalarVal2;
    out.textVal = textVal.clone();
    out.jsonVal = jsonVal.clone();
    out.multiIndices = multiIndices.clone();
    return out;
}

UiHtmlOutgoingEvent UiHtmlOutgoingEvent::clone() const
{
    UiHtmlOutgoingEvent out;
    out.seq = seq;
    out.name = name.clone();
    out.dataJson = dataJson.clone();
    return out;
}

namespace detail {

namespace {

constexpr keel::StringRef kUiSessionKey = "m_ui_session";

struct EventDataPayload final : public NativePayload {
    keel::String clsName;
    keel::Array<keel::String> fieldNames;
    keel::Array<Value> fieldValues;

    keel::Arc<NativePayload> clone(keel::Allocator *alloc = nullptr) const override
    {
        auto *res = alloc ? alloc : keel::default_allocator();
        auto p = keel::make_arc_in<EventDataPayload>(res);
        p->clsName = clsName.clone(res);
        p->fieldNames.reserve(fieldNames.size());
        for (keel::usize i = 0; i < fieldNames.size(); ++i)
            p->fieldNames.push_back(fieldNames[i].clone(res));
        p->fieldValues = fieldValues.clone(res);
        return p;
    }

    keel::StringRef concreteClassName() const noexcept override { return clsName.as_ref(); }
};

bool eventDataPropGet(const Value &self, keel::StringRef name, Value &out, CallContext &)
{
    if (!self.isObject() || objects::count(self) != 1)
        return false;
    const ObjectState *st = objects::stateConst(self);
    if (!st || !st->native)
        return false;
    const auto *p = dynamic_cast<const EventDataPayload *>(st->native.get());
    if (!p)
        return false;
    for (keel::usize i = 0; i < p->fieldNames.size(); ++i) {
        if (p->fieldNames[i].as_ref() == name) {
            out = p->fieldValues[i];
            return true;
        }
    }
    return false;
}

bool eventDataPropSet(Value &self, keel::StringRef name, const Value &, CallContext &)
{
    auto msg = keel::format("You cannot set the read-only property '{}' of '{}'.",
                            name, objects::classNameRef(self));
    throw Error(msg.c_str(), 0, 0, "set", "", "numkit:ui:ReadOnlyEventProperty");
}

void registerOneEventClass(Engine &engine, keel::StringRef className,
                           keel::ArrayRef<keel::StringRef> propList)
{
    BuiltinClass cls;
    cls.name = keel::String::from(className);
    cls.isHandle = false;
    cls.superclasses.push_back(keel::String::from("event.EventData"));
    for (keel::usize i = 0; i < propList.size(); ++i) {
        cls.propNames.push_back(keel::String::from(propList[i]));
        PropMeta pm;
        pm.name = keel::String::from(propList[i]);
        pm.getAccess = keel::String::from("public");
        pm.setAccess = keel::String::from("private");
        cls.propMeta.push_back(keel::move(pm));
    }
    cls.propGet = &eventDataPropGet;
    cls.propSet = &eventDataPropSet;
    engine.registerClass(keel::move(cls));
}

void runCallbackImmediate(Engine &engine, gfx::NodeId srcId,
                          const Value &cb, const Value &eventObj)
{
    if (cb.isEmpty())
        return;
    if (cb.isText() && cb.toString().empty())
        return;

    auto &sess = ensureSession(engine);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();
    const Value srcHandle = (srcId > 0 && scene.hasNode(srcId))
        ? scene.makeHandleValue(srcId, mr)
        : scene.makeEmptyPlaceholder(mr);

    sess.callbackObjStack.push_back(srcId);
    const bool prevExec = sess.executingCallback;
    sess.executingCallback = true;
    struct Guard {
        UiSessionAttachment &s;
        bool prev;
        ~Guard() noexcept {
            if (!s.callbackObjStack.empty())
                s.callbackObjStack.pop_back();
            s.executingCallback = prev;
        }
    } guard{sess, prevExec};

    if (cb.isFuncHandle()) {
        Value args[2] = {srcHandle, eventObj};
        keel::discard(engine.callFunctionHandleMulti(cb, keel::ArrayRef<Value>(args, 2u), 0u));
    } else if (cb.isCell() && cb.numel() >= 1u) {
        const Value &fn = cells::at(cb, 0u);
        if (!fn.isFuncHandle()) {
            throw Error("Cell callback first element must be a function handle.",
                        0, 0, "callback", "", "numkit:ui:InvalidCallback");
        }
        keel::Array<Value> callArgs(mr);
        callArgs.reserve(1u + cb.numel());
        callArgs.push_back(srcHandle);
        callArgs.push_back(eventObj);
        for (keel::usize i = 1u; i < cb.numel(); ++i)
            callArgs.push_back(cells::at(cb, i));
        keel::discard(engine.callFunctionHandleMulti(fn, callArgs.as_ref(), 0u));
    } else if (cb.isText()) {
        const keel::String code = cb.toString();
        if (!code.empty())
            keel::discard(engine.eval(code.as_ref(), /*suppressTopLevelDisplay=*/true));
    }
}

} // namespace

UiSessionAttachment &ensureSession(Engine &engine)
{
    if (auto *att = engine.findAttachment(kUiSessionKey))
        return *static_cast<UiSessionAttachment *>(att);
    return static_cast<UiSessionAttachment &>(
        engine.setAttachment(kUiSessionKey, keel::make_unique<UiSessionAttachment>()));
}

const UiSessionAttachment *findSession(const Engine &engine) noexcept
{
    return static_cast<const UiSessionAttachment *>(engine.findAttachment(kUiSessionKey));
}

void registerEventDataClasses(Engine &engine)
{
    static constexpr keel::StringRef kBaseProps[] = {"Source", "EventName"};
    static constexpr keel::StringRef kValChangedProps[] = {"Source", "EventName", "Value", "PreviousValue"};
    static constexpr keel::StringRef kValChangingProps[] = {"Source", "EventName", "Value"};
    static constexpr keel::StringRef kSelChangedProps[] = {"Source", "EventName", "OldValue", "NewValue", "Selection", "PreviousSelection"};
    static constexpr keel::StringRef kCellEditProps[] = {"Source", "EventName", "Indices", "DisplayIndices", "PreviousData", "EditData", "NewData", "Error"};
    static constexpr keel::StringRef kCellSelProps[] = {"Source", "EventName", "Indices", "DisplayIndices"};
    static constexpr keel::StringRef kClickProps[] = {"Source", "EventName", "InteractionInformation"};
    static constexpr keel::StringRef kTreeNodeProps[] = {"Source", "EventName", "Node"};
    static constexpr keel::StringRef kCheckedProps[] = {"Source", "EventName", "CheckedNodes", "PreviousCheckedNodes"};
    static constexpr keel::StringRef kDialogProps[] = {"Source", "EventName", "SelectedOption", "SelectedOptionIndex"};
    static constexpr keel::StringRef kHtmlEventProps[] = {"Source", "EventName", "HTMLEventName", "HTMLEventData"};
    static constexpr keel::StringRef kDataChangedProps[] = {"Source", "EventName", "Data", "PreviousData"};
    static constexpr keel::StringRef kWinMouseProps[] = {"Source", "EventName", "Point"};

    registerOneEventClass(engine, "matlab.ui.eventdata.ButtonPushedData", kBaseProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.ValueChangedData", kValChangedProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.ValueChangingData", kValChangingProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.SelectionChangedData", kSelChangedProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.CellEditData", kCellEditProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.CellSelectionChangeData", kCellSelProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.ClickedData", kClickProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.DoubleClickedData", kClickProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.HyperlinkClickedData", kClickProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.NodeExpandedData", kTreeNodeProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.NodeCollapsedData", kTreeNodeProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.CheckedNodesChangedData", kCheckedProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.MenuSelectedData", kBaseProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.CloseRequestData", kBaseProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.DialogResponseData", kDialogProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.HTMLEventReceivedData", kHtmlEventProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.DataChangedData", kDataChangedProps);
    registerOneEventClass(engine, "matlab.ui.eventdata.WindowMouseData", kWinMouseProps);
}

Value makeEventDataObject(
    keel::StringRef className,
    keel::StringRef eventName,
    const Value &sourceHandle,
    keel::ArrayRef<keel::StringRef> extraNames,
    keel::ArrayRef<Value> extraValues,
    keel::Allocator *mr
)
{
    auto *res = mr ? mr : keel::default_allocator();
    auto payload = keel::make_arc_in<EventDataPayload>(res);
    payload->clsName = keel::String::from(className, res);
    payload->fieldNames.push_back(keel::String::from("Source", res));
    payload->fieldValues.push_back(sourceHandle);
    payload->fieldNames.push_back(keel::String::from("EventName", res));
    payload->fieldValues.push_back(Value::fromString(eventName, res));
    const keel::usize n = keel::min(extraNames.size(), extraValues.size());
    for (keel::usize i = 0; i < n; ++i) {
        payload->fieldNames.push_back(keel::String::from(extraNames[i], res));
        payload->fieldValues.push_back(extraValues[i]);
    }
    auto st = keel::make_arc_in<ObjectState>(res, res);
    st->native = keel::move(payload);
    return objects::create(className, keel::move(st), /*isHandle=*/false, res);
}

void invokeUiCallback(
    Engine &engine,
    gfx::NodeId srcId,
    const Value &callbackProp,
    const Value &eventObj
)
{
    if (callbackProp.isEmpty())
        return;
    if (callbackProp.isText() && callbackProp.toString().empty())
        return;

    auto &sess = ensureSession(engine);
    const auto &scene = gfx::scene(engine);
    if (sess.executingCallback && !sess.callbackObjStack.empty()) {
        const gfx::NodeId activeId = sess.callbackObjStack.back();
        if (scene.hasNode(activeId) && scene.hasProperty(activeId, "Interruptible")) {
            const keel::String intr = scene.getProperty(activeId, "Interruptible").toString();
            if (gfx::asciiEqualNoCase(intr, "off")) {
                keel::String busy = keel::String::from("queue");
                if (scene.hasNode(srcId) && scene.hasProperty(srcId, "BusyAction"))
                    busy = scene.getProperty(srcId, "BusyAction").toString();
                if (gfx::asciiEqualNoCase(busy, "cancel"))
                    return;
                sess.queuedCallbacks.push_back(QueuedUiCallback{srcId, callbackProp, eventObj});
                return;
            }
        }
    }

    runCallbackImmediate(engine, srcId, callbackProp, eventObj);
    if (!sess.executingCallback)
        drainQueuedUiCallbacks(engine);
}

void drainQueuedUiCallbacks(Engine &engine)
{
    auto &sess = ensureSession(engine);
    if (sess.executingCallback)
        return;
    while (!sess.queuedCallbacks.empty()) {
        QueuedUiCallback next = sess.queuedCallbacks[0];
        sess.queuedCallbacks.erase(0);
        runCallbackImmediate(engine, next.srcId, next.callback, next.eventObj);
    }
}

} // namespace detail

keel::Array<UiModalDialogState> activeDialogsForFigure(const Engine &engine, gfx::NodeId figId)
{
    keel::Array<UiModalDialogState> out;
    const auto *sess = detail::findSession(engine);
    if (!sess)
        return out;
    const auto &scene = gfx::scene(engine);
    for (keel::usize i = 0; i < sess->dialogs.size(); ++i) {
        const UiModalDialogState &d = sess->dialogs[i];
        if (d.kind == UiModalKind::Progress && (d.progressNodeId <= 0 || !scene.hasNode(d.progressNodeId)))
            continue;
        if (figId == gfx::kInvalidNodeId || d.figId == figId)
            out.push_back(d.clone());
    }
    return out;
}

keel::u64 uiStateGeneration(const Engine &engine) noexcept
{
    const auto *sess = detail::findSession(engine);
    return sess ? sess->dialogGeneration : 0u;
}

void setUiWaitPump(Engine &engine, UiWaitPumpFn pump)
{
    detail::ensureSession(engine).waitPump = keel::move(pump);
}

void setExportAppHook(Engine &engine, ExportAppHookFn hook)
{
    detail::ensureSession(engine).exportHook = keel::move(hook);
}

} // namespace numkit::m_ui
