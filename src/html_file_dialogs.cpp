// src/html_file_dialogs.cpp
//
// `uihtml` JSON codec, `sendEventToHTMLSource`, `HTMLSource` resolution,
// and host-delegated file picker / editor builtins (`uigetfile`, `uiputfile`,
// `uigetdir`, `edit`) with zero sockets or platform UI dependencies.

#include "m_ui_internal.hpp"

#include <keel/arena.h>
#include <keel/format.h>
#include <keel/json.h>
#include <keel/math.h>
#include <numkit/value/argcheck.hpp>
#include <numkit/value/cell_ops.hpp>
#include <numkit/value/coercions.hpp>
#include <numkit/value/error.hpp>
#include <numkit/value/string_ops.hpp>
#include <numkit/value/struct_ops.hpp>

namespace numkit::m_ui {

namespace {

constexpr keel::usize kMaxQueuedHtmlEventsPerNode = 128u;

Engine &engOf(CallContext &ctx) noexcept
{
    return *static_cast<Engine *>(ctx.engine);
}

void writeJsonValue(const Value &v, keel::json::Writer &w)
{
    if (v.type() == ValueType::STRING && v.numel() != 1u) {
        w.begin_array();
        for (keel::usize i = 0u; i < v.numel(); ++i) {
            if (strings::isMissing(v, i))
                w.null_value();
            else
                w.string_value(strings::elemRef(v, i));
        }
        w.end_array();
        return;
    }
    if (v.isText()) {
        if (v.type() == ValueType::STRING && strings::isMissing(v, 0u)) {
            w.null_value();
            return;
        }
        w.string_value(v.toString().as_ref());
        return;
    }
    if (v.isLogical() && v.numel() == 1u) {
        w.bool_value(v.toBool());
        return;
    }
    if (v.isCell()) {
        w.begin_array();
        for (keel::usize i = 0u; i < v.numel(); ++i)
            writeJsonValue(cells::at(v, i), w);
        w.end_array();
        return;
    }
    if (v.isStruct()) {
        if (v.numel() == 0u) {
            w.begin_array();
            w.end_array();
            return;
        }
        const auto fields = structs::fieldNamesInOrder(v);
        if (v.numel() == 1u) {
            w.begin_object();
            for (keel::usize i = 0u; i < fields.size(); ++i) {
                w.key(fields[i].as_ref());
                writeJsonValue(structs::field(v, fields[i]), w);
            }
            w.end_object();
            return;
        }
        w.begin_array();
        for (keel::usize elem = 0u; elem < v.numel(); ++elem) {
            w.begin_object();
            const auto &m = structs::arrayElem(v, elem);
            for (keel::usize fi = 0u; fi < fields.size(); ++fi) {
                w.key(fields[fi].as_ref());
                if (const Value *fv = m.get(fields[fi]))
                    writeJsonValue(*fv, w);
                else
                    w.null_value();
            }
            w.end_object();
        }
        w.end_array();
        return;
    }
    if (v.isLogical()) {
        if (v.isEmpty()) {
            w.begin_array();
            w.end_array();
            return;
        }
        const auto span = v.logicalSpan();
        const keel::usize R = v.dims().rows();
        const keel::usize C = v.dims().cols();
        if (R == 1u || C == 1u) {
            w.begin_array();
            for (keel::usize i = 0u; i < v.numel(); ++i)
                w.bool_value(span[i] != 0u);
            w.end_array();
            return;
        }
        w.begin_array();
        for (keel::usize r = 0u; r < R; ++r) {
            w.begin_array();
            for (keel::usize c = 0u; c < C; ++c)
                w.bool_value(span[r + c * R] != 0u);
            w.end_array();
        }
        w.end_array();
        return;
    }
    if (v.isNumeric()) {
        if (v.isEmpty()) {
            w.begin_array();
            w.end_array();
            return;
        }
        auto emitScalar = [&](keel::f64 d) {
            if (!keel::is_finite(d))
                w.null_value();
            else
                w.double_value(d);
        };
        if (v.numel() == 1u) {
            emitScalar(v.toComplexScalar().real());
            return;
        }
        keel::ArenaTemp scratch = keel::get_scratch();
        const auto dv = coerce::viewDouble(v, scratch);
        const keel::usize R = v.dims().rows();
        const keel::usize C = v.dims().cols();
        if (R == 1u || C == 1u) {
            w.begin_array();
            for (keel::usize i = 0u; i < v.numel(); ++i)
                emitScalar(dv[i]);
            w.end_array();
            return;
        }
        w.begin_array();
        for (keel::usize r = 0u; r < R; ++r) {
            w.begin_array();
            for (keel::usize c = 0u; c < C; ++c)
                emitScalar(dv[r + c * R]);
            w.end_array();
        }
        w.end_array();
        return;
    }
    w.null_value();
}

Value readJsonView(keel::json::ValueView view, keel::Allocator *mr)
{
    switch (view.kind()) {
    case keel::json::Kind::Absent:
    case keel::json::Kind::Null:
        return Value::matrix(0u, 0u, ValueType::DOUBLE, mr);
    case keel::json::Kind::Bool:
        return Value::logicalScalar(view.bool_or(false), mr);
    case keel::json::Kind::Int:
    case keel::json::Kind::Uint:
    case keel::json::Kind::Double:
        return Value::scalar(view.f64_or(0.0), mr);
    case keel::json::Kind::String:
        return Value::fromString(view.str_or({}), mr);
    case keel::json::Kind::Object: {
        Value st = structs::create(mr);
        for (const auto member : view.object_or_empty())
            structs::setField(st, 0u, member.key, readJsonView(member.value, mr));
        return st;
    }
    case keel::json::Kind::Array: {
        const keel::json::ArrayView arr = view.array_or_empty();
        if (arr.empty())
            return Value::matrix(0u, 0u, ValueType::DOUBLE, mr);

        bool anyNum = false;
        bool allNumOrNull = true;
        for (const keel::json::ValueView el : arr) {
            const auto k = el.kind();
            if (k == keel::json::Kind::Int || k == keel::json::Kind::Uint || k == keel::json::Kind::Double) {
                anyNum = true;
            } else if (k != keel::json::Kind::Null) {
                allNumOrNull = false;
                break;
            }
        }
        if (anyNum && allNumOrNull) {
            Value v = Value::matrix(arr.size(), 1u, ValueType::DOUBLE, mr);
            keel::f64 *dst = v.dataMut<keel::f64>();
            keel::usize idx = 0u;
            for (const keel::json::ValueView el : arr) {
                dst[idx++] = (el.kind() == keel::json::Kind::Null)
                    ? keel::Limits<keel::f64>::quiet_nan()
                    : el.f64_or(0.0);
            }
            return v;
        }

        keel::Array<Value> elems(mr);
        elems.reserve(arr.size());
        for (const keel::json::ValueView el : arr)
            elems.push_back(readJsonView(el, mr));

        bool allSameStruct = elems[0].isStruct() && elems[0].numel() == 1u;
        if (allSameStruct) {
            const keel::Array<keel::String> f0 = structs::fieldNamesInOrder(elems[0], mr);
            for (keel::usize i = 1u; i < elems.size(); ++i) {
                if (!elems[i].isStruct() || elems[i].numel() != 1u
                    || structs::fields(elems[i]).size() != f0.size()) {
                    allSameStruct = false;
                    break;
                }
                for (keel::usize k = 0u; k < f0.size(); ++k) {
                    if (!structs::hasField(elems[i], f0[k])) {
                        allSameStruct = false;
                        break;
                    }
                }
                if (!allSameStruct) break;
            }
            if (allSameStruct) {
                Value sa = structs::createArray(elems.size(), 1u, mr);
                for (keel::usize i = 0u; i < elems.size(); ++i) {
                    for (keel::usize k = 0u; k < f0.size(); ++k)
                        structs::setField(sa, i, f0[k], structs::field(elems[i], f0[k]));
                }
                return sa;
            }
        }

        Value cell = cells::create(elems.size(), 1u, mr);
        for (keel::usize i = 0u; i < elems.size(); ++i)
            cells::atMut(cell, i) = keel::move(elems[i]);
        return cell;
    }
    }
    return Value::matrix(0u, 0u, ValueType::DOUBLE, mr);
}

void parseDialogFilterSpec(const Value &spec, keel::Array<UiFileDialogFilter> &outFilters)
{
    if (spec.isEmpty())
        return;
    if (spec.isText() && (spec.isChar() || spec.numel() == 1u)) {
        const keel::String pat = spec.toString();
        if (!pat.empty()) {
            UiFileDialogFilter f;
            f.pattern = pat.clone();
            f.label = pat.clone();
            outFilters.push_back(keel::move(f));
        }
        return;
    }
    if (spec.isString()) {
        const keel::usize rows = spec.dims().rows();
        const keel::usize cols = spec.dims().cols();
        for (keel::usize r = 0u; r < rows; ++r) {
            UiFileDialogFilter f;
            f.pattern = keel::String::from(strings::elemRef(spec, r));
            f.label = (cols >= 2u) ? keel::String::from(strings::elemRef(spec, r + rows)) : f.pattern.clone();
            if (!f.pattern.empty())
                outFilters.push_back(keel::move(f));
        }
        return;
    }
    if (spec.isCell()) {
        const keel::usize rows = spec.dims().rows();
        const keel::usize cols = spec.dims().cols();
        if (rows == 1u && cols == 2u && cells::at(spec, 0u).isText() && cells::at(spec, 1u).isText()) {
            UiFileDialogFilter f;
            f.pattern = cells::at(spec, 0u).toString();
            f.label = cells::at(spec, 1u).toString();
            if (!f.pattern.empty())
                outFilters.push_back(keel::move(f));
            return;
        }
        for (keel::usize r = 0u; r < rows; ++r) {
            UiFileDialogFilter f;
            f.pattern = cells::at(spec, r).toString();
            f.label = (cols >= 2u) ? cells::at(spec, r + rows).toString() : f.pattern.clone();
            if (!f.pattern.empty())
                outFilters.push_back(keel::move(f));
        }
    }
}

void splitFileAndFolder(keel::StringRef fullPath, keel::String &outFile, keel::String &outFolder)
{
    keel::usize sepPos = keel::kInvalidIndex;
    char sepChar = '/';
    for (keel::usize i = 0u; i < fullPath.size(); ++i) {
        if (fullPath[i] == '/' || fullPath[i] == '\\') {
            sepPos = i;
            sepChar = fullPath[i];
        }
    }
    if (sepPos == keel::kInvalidIndex) {
        outFile = keel::String::from(fullPath);
        outFolder = keel::String::from("./");
        return;
    }
    outFile = keel::String::from(fullPath.substr(sepPos + 1u));
    outFolder = keel::String::from(fullPath.substr(0u, sepPos + 1u));
    if (outFolder.empty())
        outFolder.push_back(sepChar);
}

void runFileDialogCommon(UiFileDialogMode mode, keel::ArrayRef<Value> args,
                         keel::usize nargout, keel::MutArrayRef<Value> outs,
                         CallContext &ctx, keel::StringRef fnName)
{
    Engine &engine = engOf(ctx);
    keel::Allocator *mr = engine.allocator();

    UiFileDialogRequest req;
    req.mode = mode;
    req.title = keel::String::from(mode == UiFileDialogMode::SaveFile ? "Select File to Write" : "Select File to Open");

    keel::usize positionalEnd = args.size();
    while (positionalEnd >= 2u && args[positionalEnd - 2u].isText() &&
           args[positionalEnd - 2u].toString().as_ref().equals_ignore_ascii_case("MultiSelect")) {
        const Value &mv = args[positionalEnd - 1u];
        if (mv.isText())
            req.multiSelect = mv.toString().as_ref().equals_ignore_ascii_case("on");
        else if (mv.isLogical() || mv.isNumeric())
            req.multiSelect = mv.toBool();
        positionalEnd -= 2u;
    }
    if (mode == UiFileDialogMode::SaveFile)
        req.multiSelect = false;

    if (positionalEnd >= 1u)
        parseDialogFilterSpec(args[0], req.filters);
    if (positionalEnd >= 2u && args[1].isText())
        req.title = args[1].toString();
    if (positionalEnd >= 3u && args[2].isText())
        req.defaultPath = args[2].toString();
    if (positionalEnd > 3u)
        throw Error(keel::format("{}: too many input arguments.", fnName).c_str(),
                    0, 0, fnName.data(), "", "numkit:ui:TooManyInputs");

    auto &sess = detail::ensureSession(engine);
    UiFileDialogResult res;
    if (static_cast<bool>(sess.fileDialogHook))
        res = sess.fileDialogHook(engine, req);

    if (!res.accepted || res.paths.empty()) {
        if (!outs.empty()) outs[0] = Value::scalar(0.0, mr);
        if (nargout >= 2u && outs.size() >= 2u) outs[1] = Value::scalar(0.0, mr);
        if (nargout >= 3u && outs.size() >= 3u) outs[2] = Value::scalar(0.0, mr);
        return;
    }

    keel::String firstFile;
    keel::String folder;
    splitFileAndFolder(res.paths[0].as_ref(), firstFile, folder);
    if (req.multiSelect && res.paths.size() > 1u) {
        Value cellFiles = cells::create(1u, res.paths.size(), mr);
        for (keel::usize i = 0u; i < res.paths.size(); ++i) {
            keel::String fi;
            keel::String fo;
            splitFileAndFolder(res.paths[i].as_ref(), fi, fo);
            cells::atMut(cellFiles, i) = Value::fromString(fi, mr);
        }
        if (!outs.empty()) outs[0] = keel::move(cellFiles);
    } else {
        if (!outs.empty()) outs[0] = Value::fromString(firstFile, mr);
    }
    if (nargout >= 2u && outs.size() >= 2u)
        outs[1] = Value::fromString(folder, mr);
    if (nargout >= 3u && outs.size() >= 3u)
        outs[2] = Value::scalar(keel::as<keel::f64>(keel::max<keel::i32>(1, res.filterIndex1)), mr);
}

void builtin_sendEventToHTMLSource(keel::ArrayRef<Value> args, keel::usize,
                                   keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    argcheck::checkNargin(args.size(), 2u, 3u, "sendEventToHTMLSource");
    Engine &engine = engOf(ctx);
    auto &scene = gfx::scene(engine);
    keel::Allocator *mr = engine.allocator();

    const gfx::NodeId hid = graphicsHandleIdOf(args[0]);
    if (hid <= 0 || !scene.hasNode(hid) || scene.classOf(hid) != gfx::ClassId::UiHtml) {
        throw Error("sendEventToHTMLSource: first argument must be a valid uihtml handle.",
                    0, 0, "sendEventToHTMLSource", "", "numkit:ui:InvalidHtmlHandle");
    }
    if (!args[1].isText()) {
        throw Error("sendEventToHTMLSource: eventName must be text.",
                    0, 0, "sendEventToHTMLSource", "", "numkit:ui:InvalidHtmlEventName");
    }
    const keel::String eventName = args[1].toString();
    if (eventName.empty()) {
        throw Error("sendEventToHTMLSource: eventName must be non-empty.",
                    0, 0, "sendEventToHTMLSource", "", "numkit:ui:InvalidHtmlEventName");
    }

    const keel::String jsonPayload = (args.size() >= 3u)
        ? encodeUiHtmlJson(args[2], mr)
        : keel::String::from("null");

    auto &sess = detail::ensureSession(engine);
    detail::UiHtmlEventQueue *q = sess.htmlQueues.get(hid);
    if (!q) {
        sess.htmlQueues.put(hid, detail::UiHtmlEventQueue{});
        q = sess.htmlQueues.get(hid);
    }
    if (q->events.size() >= kMaxQueuedHtmlEventsPerNode)
        q->events.erase(0u);
    UiHtmlOutgoingEvent evt;
    evt.seq = q->nextSeq++;
    evt.name = eventName.clone();
    evt.dataJson = jsonPayload.clone();
    q->events.push_back(keel::move(evt));

    ++sess.dialogGeneration;
    engine.notifyDrawnow(sys::DrawnowMode::LimitRate, /*allowCallbacks=*/true);
    if (!outs.empty())
        outs[0] = Value();
}

void builtin_uigetfile(keel::ArrayRef<Value> args, keel::usize nargout,
                       keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    runFileDialogCommon(UiFileDialogMode::OpenFile, args, nargout, outs, ctx, "uigetfile");
}

void builtin_uiputfile(keel::ArrayRef<Value> args, keel::usize nargout,
                       keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    runFileDialogCommon(UiFileDialogMode::SaveFile, args, nargout, outs, ctx, "uiputfile");
}

void builtin_uigetdir(keel::ArrayRef<Value> args, keel::usize,
                      keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    argcheck::checkNargin(args.size(), 0u, 2u, "uigetdir");
    Engine &engine = engOf(ctx);
    keel::Allocator *mr = engine.allocator();

    UiFileDialogRequest req;
    req.mode = UiFileDialogMode::SelectDirectory;
    req.title = keel::String::from("Select Directory to Open");
    if (args.size() >= 1u && args[0].isText())
        req.defaultPath = args[0].toString();
    if (args.size() >= 2u && args[1].isText())
        req.title = args[1].toString();

    auto &sess = detail::ensureSession(engine);
    UiFileDialogResult res;
    if (static_cast<bool>(sess.fileDialogHook))
        res = sess.fileDialogHook(engine, req);

    if (!res.accepted || res.paths.empty()) {
        if (!outs.empty()) outs[0] = Value::scalar(0.0, mr);
        return;
    }
    if (!outs.empty())
        outs[0] = Value::fromString(res.paths[0], mr);
}

void builtin_edit(keel::ArrayRef<Value> args, keel::usize,
                  keel::MutArrayRef<Value> outs, CallContext &ctx)
{
    Engine &engine = engOf(ctx);
    auto &sess = detail::ensureSession(engine);
    for (keel::usize i = 0u; i < args.size(); ++i) {
        if (!args[i].isText())
            continue;
        keel::String target = args[i].toString();
        if (target.empty())
            continue;
        auto rp = engine.resolvePath(target.as_ref());
        if (rp.fs && !rp.fs->exists(rp.path)) {
            keel::String withExt = target.clone();
            withExt.append(".m");
            auto rpExt = engine.resolvePath(withExt.as_ref());
            if (rpExt.fs && rpExt.fs->exists(rpExt.path))
                rp = keel::move(rpExt);
        }
        if (static_cast<bool>(sess.openEditorHook))
            keel::discard(sess.openEditorHook(engine, rp.path.as_ref()));
    }
    if (!outs.empty())
        outs[0] = Value();
}

} // namespace

void setFileDialogHook(Engine &engine, FileDialogHookFn hook)
{
    detail::ensureSession(engine).fileDialogHook = keel::move(hook);
}

void setOpenEditorHook(Engine &engine, OpenEditorHookFn hook)
{
    detail::ensureSession(engine).openEditorHook = keel::move(hook);
}

keel::String encodeUiHtmlJson(const Value &v, keel::Allocator *mr)
{
    keel::json::WriteOptions wopts = keel::json::WriteOptions::compact();
    wopts.preserve_float_type = false;
    keel::String out(mr);
    keel::json::Writer writer(out, wopts);
    writeJsonValue(v, writer);
    writer.finish();
    return out;
}

Value decodeUiHtmlJson(keel::StringRef jsonText, keel::Allocator *mr)
{
    const keel::StringRef trimmed = jsonText.trim();
    if (trimmed.empty())
        return Value::matrix(0u, 0u, ValueType::DOUBLE, mr);
    keel::ArenaTemp scratch = keel::get_scratch(mr);
    keel::json::ParseOptions popts;
    popts.allow_utf8_bom = true;
    auto doc = keel::json::parse(trimmed, popts, scratch.allocator());
    if (doc.is_err())
        return Value::matrix(0u, 0u, ValueType::DOUBLE, mr);
    return readJsonView(doc->root(), mr);
}

keel::String resolveUiHtmlSource(const Engine &engine, keel::StringRef rawSource)
{
    const keel::StringRef trimmed = rawSource.trim();
    if (trimmed.empty())
        return {};
    if (trimmed.starts_with("<") ||
        trimmed.starts_with("http://") ||
        trimmed.starts_with("https://") ||
        trimmed.starts_with("data:") ||
        trimmed.starts_with("file://")) {
        return keel::String::from(rawSource);
    }
    auto rp = engine.resolvePath(trimmed);
    if (rp.fs && rp.fs->exists(rp.path))
        return rp.path.clone();

    const auto &paths = engine.path();
    for (keel::usize i = 0u; i < paths.size(); ++i) {
        keel::String candidate = paths[i].clone();
        if (!candidate.empty() && candidate[candidate.size() - 1u] != '/' &&
            candidate[candidate.size() - 1u] != '\\') {
            candidate.push_back('/');
        }
        candidate.append(trimmed);
        auto prp = engine.resolvePath(candidate.as_ref());
        if (prp.fs && prp.fs->exists(prp.path))
            return prp.path.clone();
    }
    return rp.path.empty() ? keel::String::from(rawSource) : rp.path.clone();
}

keel::Array<UiHtmlOutgoingEvent> pendingHtmlEventsForNode(
    const Engine &engine, gfx::NodeId htmlNodeId, keel::u64 afterSeq)
{
    keel::Array<UiHtmlOutgoingEvent> out;
    const auto *sess = detail::findSession(engine);
    if (!sess)
        return out;
    const detail::UiHtmlEventQueue *q = sess->htmlQueues.get(htmlNodeId);
    if (!q)
        return out;
    for (keel::usize i = 0u; i < q->events.size(); ++i) {
        if (q->events[i].seq > afterSeq)
            out.push_back(q->events[i].clone());
    }
    return out;
}

namespace detail {

void registerUiHtmlAndFileDialogBuiltins(Engine &engine)
{
    static constexpr BuiltinEntry kEntries[] = {
        {"sendEventToHTMLSource", &builtin_sendEventToHTMLSource, 0},
        {"uigetfile",             &builtin_uigetfile,             3},
        {"uiputfile",             &builtin_uiputfile,             3},
        {"uigetdir",              &builtin_uigetdir,              1},
        {"edit",                  &builtin_edit,                  0},
    };
    engine.registerFunctions(kEntries);
}

} // namespace detail
} // namespace numkit::m_ui
