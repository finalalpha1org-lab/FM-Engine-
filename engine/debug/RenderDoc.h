#pragma once
// FM Engine — RenderDoc integration.
//
// Mirrors FIFE's RenderDoc integration (fifengine/fifengine, LGPL-2.1):
// runtime-gated frame capture with GL debug markers. In FIFE this is
// enabled with `setRenderDocEnabled(true)` and provides in-app API
// integration for frame captures, GL debug markers and resource labels
// with no build dependency.
//
// FM Engine adaptation:
//   - Default build: no dependency on RenderDoc. The class tracks the
//     enabled flag and all marker calls are no-ops, so game code can
//     always call RenderDoc::beginLabel() etc.
//   - Opt-in build (-DFM_ENABLE_RENDERDOC): loads the RenderDoc C API at
//     startup (RDGetAPI) and issues frame captures / markers through it.
//     The RenderDoc SDK header must be on the include path.

#include <string>

namespace fm {

class RenderDoc {
public:
    // Enables/disables frame capture at runtime (FIFE: setRenderDocEnabled).
    static void setEnabled(bool p_enabled) { enabled_ = p_enabled; }
    static bool isEnabled() { return enabled_; }

    // Marks the start/end of a frame. When a capture is armed (via
    // beginCapture()) the frame is captured between these calls.
    static void beginFrame() {
#ifdef FM_ENABLE_RENDERDOC
        if (api_ && enabled_ && captureArmed_) {
            api_->RDStartFrameCapture(captureToken_, nullptr);
        }
#endif
    }

    static void endFrame() {
#ifdef FM_ENABLE_RENDERDOC
        if (api_ && enabled_ && captureArmed_) {
            api_->RDEndFrameCapture(captureToken_, nullptr);
        }
#endif
        captureArmed_ = false;
    }

    // Arms a capture for the next beginFrame/endFrame pair.
    static void beginCapture() { captureArmed_ = true; }
    static bool captureArmed() { return captureArmed_; }

    // GL debug marker helpers (FIFE: GL debug markers / resource labels).
    // No-ops unless RenderDoc is compiled in and enabled.
    static void beginLabel(const std::string& p_label) {
        (void)p_label;
#ifdef FM_ENABLE_RENDERDOC
        if (api_ && enabled_) {
            api_->RDMarkLabel(captureToken_, p_label.c_str());
        }
#endif
    }

    static void endLabel() {
#ifdef FM_ENABLE_RENDERDOC
        if (api_ && enabled_) {
            api_->RDEndLabel(captureToken_);
        }
#endif
    }

    // Loads the RenderDoc API. Returns true when the API is available.
    // Called once at engine startup when FM_ENABLE_RENDERDOC is defined.
    static bool loadApi() {
#ifdef FM_ENABLE_RENDERDOC
        if (api_) return true;
        extern "C" uint32_t RDGetAPI(void** p_api);
        if (RDGetAPI(reinterpret_cast<void**>(&api_)) == 0x00000001) {
            return true;
        }
        api_ = nullptr;
        return false;
#else
        return false;
#endif
    }

private:
    inline static bool enabled_ = false;
    inline static bool captureArmed_ = false;

#ifdef FM_ENABLE_RENDERDOC
    // RenderDoc C API function table (renderdoc.h).
    struct RDAPI;
    inline static RDAPI* api_ = nullptr;
    inline static uint64_t captureToken_ = 0;
#endif
};

} // namespace fm
