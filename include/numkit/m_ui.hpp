/// @file m_ui.hpp
/// @defgroup group_m_ui Modern App Designer UI Components & Event Dispatch
/// @brief Handle Graphics UI constructors (`uifigure`, `uigridlayout`, `ui*`), `matlab.ui.eventdata.*` classes, modal dialogs, `uiwait`/`uiresume`, and `exportapp`.
#pragma once

#include <keel/array.h>
#include <keel/core.h>
#include <keel/function.h>
#include <keel/ref.h>
#include <keel/string.h>

#include <numkit/graphics/property_schema.hpp>
#include <numkit/value/value.hpp>

namespace numkit {
class Engine;
} // namespace numkit

namespace numkit::m_ui {

/// @addtogroup group_m_ui
/// @{

enum class UiInteractionKind : keel::u8 {
    ButtonPush = 0,
    ToggleValue,
    SetScalar,
    ChangingScalar,
    SetRange,
    SetText,
    ChangingText,
    SelectIndex,
    SelectTab,
    SelectTreeNode,
    ToggleTreeNodeCheck,
    SetTreeNodeExpanded,
    EditTableCell,
    SelectTableCells,
    MenuSelected,
    ToolClicked,
    ImageClicked,
    DialogDismiss,
    ProgressCancel,
    CloseFigure,
    HtmlEvent,
    HtmlDataChanged,
    FigureMouseDown,
    FigureMouseMove,
    FigureMouseUp,
};

enum class UiModalKind : keel::u8 {
    Alert = 0,
    Confirm = 1,
    Progress = 2,
};

struct UiModalDialogState {
    keel::u64 dialogId = 0u;
    gfx::NodeId figId = gfx::kInvalidNodeId;
    UiModalKind kind = UiModalKind::Alert;
    gfx::NodeId progressNodeId = gfx::kInvalidNodeId;
    keel::String title{};
    keel::String message{};
    keel::String icon{};
    keel::Array<keel::String> options{};
    keel::i32 defaultOption = 1;
    keel::i32 cancelOption = 2;
    bool modal = true;
    Value closeFcn{};

    [[nodiscard]] UiModalDialogState clone() const;
};

struct UiInteractionEvent {
    UiInteractionKind kind = UiInteractionKind::ButtonPush;
    gfx::NodeId figId = gfx::kInvalidNodeId;
    gfx::NodeId nodeId = gfx::kInvalidNodeId;
    keel::u64 dialogId = 0u;
    bool boolVal = false;
    keel::i32 index1 = 1;
    keel::i32 row1 = 1;
    keel::i32 col1 = 1;
    keel::f64 scalarVal = 0.0;
    keel::f64 scalarVal2 = 0.0;
    keel::String textVal{};
    keel::String jsonVal{};
    keel::Array<keel::i32> multiIndices{};

    [[nodiscard]] UiInteractionEvent clone() const;
};

struct UiHtmlOutgoingEvent {
    keel::u64 seq = 0u;
    keel::String name{};
    keel::String dataJson{};

    [[nodiscard]] UiHtmlOutgoingEvent clone() const;
};

enum class UiFileDialogMode : keel::u8 {
    OpenFile = 0,
    SaveFile = 1,
    SelectDirectory = 2,
};

struct UiFileDialogFilter {
    keel::String label{};
    keel::String pattern{};
};

struct UiFileDialogRequest {
    UiFileDialogMode mode = UiFileDialogMode::OpenFile;
    keel::String title{};
    keel::String defaultPath{};
    bool multiSelect = false;
    keel::Array<UiFileDialogFilter> filters{};
};

struct UiFileDialogResult {
    bool accepted = false;
    keel::Array<keel::String> paths{};
    keel::i32 filterIndex1 = 1;
};

using UiWaitPumpFn = keel::Function<bool(Engine &engine, gfx::NodeId figId, keel::u64 dialogId, keel::u64 timeoutMs)>;
using ExportAppHookFn = keel::Function<bool(Engine &engine, gfx::NodeId figId, keel::StringRef filePath, keel::i32 dpi)>;
using FileDialogHookFn = keel::Function<UiFileDialogResult(Engine &engine, const UiFileDialogRequest &req)>;
using OpenEditorHookFn = keel::Function<bool(Engine &engine, keel::StringRef filePath)>;

/// @brief Install all `ui*` builtins and `matlab.ui.eventdata.*` classes onto `engine` (idempotent).
void install(Engine &engine);

/// @brief Configure the cooperative modal event pump used by `uiwait` and synchronous `uiconfirm`.
void setUiWaitPump(Engine &engine, UiWaitPumpFn pump);

/// @brief Configure the offscreen GuiKit app exporter used by `exportapp(fig, filename)`.
void setExportAppHook(Engine &engine, ExportAppHookFn hook);

/// @brief Configure the host file picker hook used by `uigetfile`, `uiputfile`, and `uigetdir`.
void setFileDialogHook(Engine &engine, FileDialogHookFn hook);

/// @brief Configure the host editor opener hook used by `edit(filename)`.
void setOpenEditorHook(Engine &engine, OpenEditorHookFn hook);

/// @brief Encode a `numkit::Value` into compact `uihtml`-compatible JSON text (`NaN`/`Inf` -> `null`).
[[nodiscard]] keel::String encodeUiHtmlJson(const Value &v, keel::Allocator *mr = nullptr);

/// @brief Decode `uihtml` JSON text into a `numkit::Value`.
[[nodiscard]] Value decodeUiHtmlJson(keel::StringRef jsonText, keel::Allocator *mr = nullptr);

/// @brief Resolve `uihtml.HTMLSource` against `engine` working directory and search path.
[[nodiscard]] keel::String resolveUiHtmlSource(const Engine &engine, keel::StringRef rawSource);

/// @brief Snapshot queued `sendEventToHTMLSource` events for `htmlNodeId` with `seq > afterSeq`.
[[nodiscard]] keel::Array<UiHtmlOutgoingEvent> pendingHtmlEventsForNode(
    const Engine &engine, gfx::NodeId htmlNodeId, keel::u64 afterSeq = 0u);

/// @brief Apply an interactive widget/dialog event from a GuiKit host and execute associated `.m` callbacks.
void dispatchUiInteraction(Engine &engine, const UiInteractionEvent &ev);

/// @brief Snapshot active modal/alert/confirm/progress dialogs attached to `figId`.
[[nodiscard]] keel::Array<UiModalDialogState> activeDialogsForFigure(const Engine &engine, gfx::NodeId figId);

/// @brief Monotonic counter incremented when dialogs or progress overlays mutate.
[[nodiscard]] keel::u64 uiStateGeneration(const Engine &engine) noexcept;

/// @}

} // namespace numkit::m_ui
