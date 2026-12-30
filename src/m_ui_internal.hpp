// src/m_ui_internal.hpp
//
// Internal EngineAttachment state and helpers for numkit::m_ui.
#pragma once

#include <keel/array.h>
#include <keel/core.h>
#include <keel/hash_map.h>
#include <keel/ref.h>
#include <keel/string.h>

#include <numkit/engine/engine.hpp>
#include <numkit/engine/engine_attachment.hpp>
#include <numkit/graphics.hpp>
#include <numkit/m_ui.hpp>

namespace numkit::m_ui::detail {

struct QueuedUiCallback {
    gfx::NodeId srcId = gfx::kInvalidNodeId;
    Value callback{};
    Value eventObj{};
};

struct ActiveConfirmResult {
    bool resolved = false;
    keel::i32 selectedIndex1 = 1;
    keel::String selectedOption{};
};

struct UiHtmlEventQueue {
    keel::u64 nextSeq = 1u;
    keel::Array<UiHtmlOutgoingEvent> events{};
};

class UiSessionAttachment final : public EngineAttachment {
public:
    bool installed = false;
    keel::u64 nextDialogId = 1u;
    keel::u64 dialogGeneration = 0u;
    keel::Array<UiModalDialogState> dialogs{};
    keel::HashMap<keel::u64, ActiveConfirmResult> confirmResults{};
    keel::HashMap<gfx::NodeId, bool> waitingFigures{};
    keel::HashMap<gfx::NodeId, UiHtmlEventQueue> htmlQueues{};
    keel::Array<gfx::NodeId> callbackObjStack{};
    keel::Array<QueuedUiCallback> queuedCallbacks{};
    bool executingCallback = false;
    UiWaitPumpFn waitPump{};
    ExportAppHookFn exportHook{};
    FileDialogHookFn fileDialogHook{};
    OpenEditorHookFn openEditorHook{};
    sys::DrawnowHookFn prevDrawnowHook{};

    void onClearAll() override
    {
        dialogs.clear();
        confirmResults.clear();
        waitingFigures.clear();
        htmlQueues.clear();
        callbackObjStack.clear();
        queuedCallbacks.clear();
        executingCallback = false;
        ++dialogGeneration;
    }
};

UiSessionAttachment &ensureSession(Engine &engine);
const UiSessionAttachment *findSession(const Engine &engine) noexcept;

void registerEventDataClasses(Engine &engine);

[[nodiscard]] Value makeEventDataObject(
    keel::StringRef className,
    keel::StringRef eventName,
    const Value &sourceHandle,
    keel::ArrayRef<keel::StringRef> extraNames,
    keel::ArrayRef<Value> extraValues,
    keel::Allocator *mr
);

void invokeUiCallback(
    Engine &engine,
    gfx::NodeId srcId,
    const Value &callbackProp,
    const Value &eventObj
);

void drainQueuedUiCallbacks(Engine &engine);

[[nodiscard]] gfx::NodeId parseOptionalParentArg(
    const gfx::GraphicsScene &scene,
    keel::ArrayRef<Value> args,
    keel::usize &ioIdx
) noexcept;

void applyUiNameValueArgs(
    gfx::GraphicsScene &scene,
    gfx::NodeId nodeId,
    keel::ArrayRef<Value> args,
    keel::usize startIdx,
    keel::StringRef caller,
    keel::Allocator *mr
);

void fireCreateFcnIfPresent(Engine &engine, gfx::NodeId nodeId);

void registerUiContainerBuiltins(Engine &engine);
void registerUiControlBuiltins(Engine &engine);
void registerUiDataMenuDialogBuiltins(Engine &engine);
void registerUiHtmlAndFileDialogBuiltins(Engine &engine);

} // namespace numkit::m_ui::detail
