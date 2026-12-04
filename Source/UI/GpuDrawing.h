#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#if JUCE_MODULE_AVAILABLE_juce_opengl
 #include <juce_opengl/juce_opengl.h>
#endif

/*  Drawing on the graphics card. On Windows JUCE already draws every window with Direct2D (on the
    card). On a Mac it draws with Core Graphics (mostly the processor): there, each of MELVILLE's
    windows gets an OpenGL context, so its painting is done on the card. It can be turned off
    (the menu under MELVILLE's name) if a Mac's card misbehaves. */

namespace melville::gpu
{
    inline bool available() noexcept
    {
       #if JUCE_MAC && JUCE_MODULE_AVAILABLE_juce_opengl
        return true;
       #else
        return false;
       #endif
    }

    inline std::atomic<bool>& wanted() { static std::atomic<bool> w { true }; return w; }

    struct Attachment;
    /** Every window's (message thread): to switch them all at once. */
    inline std::vector<Attachment*>& all() { static std::vector<Attachment*> a; return a; }

    /** One window's: attach to its content, detach before the content goes. */
    struct Attachment
    {
        Attachment() { all().push_back (this); }
        ~Attachment() { detach(); all().erase (std::remove (all().begin(), all().end(), this), all().end()); }
        Attachment (const Attachment&) = delete;
        Attachment& operator= (const Attachment&) = delete;

        void attach (juce::Component& c)
        {
            last = &c;
           #if JUCE_MAC && JUCE_MODULE_AVAILABLE_juce_opengl
            detach();
            if (! wanted().load() || juce::SystemStats::getEnvironmentVariable ("MELVILLE_NO_GPU", {}).isNotEmpty()) return;
            gl = std::make_unique<juce::OpenGLContext>();
            gl->setComponentPaintingEnabled (true);
            gl->setContinuousRepainting (false);     // (only when something changes, as before)
            gl->attachTo (c);
            target = &c;
           #else
            juce::ignoreUnused (c);
           #endif
        }

        void detach()
        {
           #if JUCE_MAC && JUCE_MODULE_AVAILABLE_juce_opengl
            if (gl != nullptr) { gl->detach(); gl.reset(); }
           #endif
            target = nullptr;
        }

        /** After the setting changes. */
        void refresh() { if (auto* c = target != nullptr ? target : last) attach (*c); }
        bool isAttached() const noexcept { return target != nullptr; }

        juce::Component* target = nullptr;
        juce::Component* last = nullptr;
       #if JUCE_MODULE_AVAILABLE_juce_opengl
        std::unique_ptr<juce::OpenGLContext> gl;
       #endif
    };

    /** The setting changed: every window follows. */
    inline void refreshAll() { for (auto* a : all()) a->refresh(); }
}
