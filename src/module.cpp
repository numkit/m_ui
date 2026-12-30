// src/module.cpp
//
// Idempotent Engine installation hub for numkit::m_ui.

#include "m_ui_internal.hpp"

#include <numkit/graphics/library.hpp>

namespace numkit::m_ui {

void install(Engine &engine)
{
    if (!engine.findExternal("figure"))
        GraphicsLibrary::install(engine);

    auto &sess = detail::ensureSession(engine);
    if (sess.installed)
        return;
    sess.installed = true;

    detail::registerEventDataClasses(engine);
    detail::registerUiContainerBuiltins(engine);
    detail::registerUiControlBuiltins(engine);
    detail::registerUiDataMenuDialogBuiltins(engine);
    detail::registerUiHtmlAndFileDialogBuiltins(engine);
}

} // namespace numkit::m_ui
