#pragma once
#include "ofMain.h"
#include <utility> // std::swap

// Small helper for GPU ping-pong FBO workflows
// Keeps a read FBO and a write FBO and lets you swap them

struct PingPongFbo {
    // Construction and copy rules ------------------------------------------

    // Default constructor, FBOs start unallocated
    PingPongFbo() = default;

    // No copying to avoid shallow GPU copies
    PingPongFbo(const PingPongFbo &) = delete;
    PingPongFbo & operator=(const PingPongFbo &) = delete;

    // Public FBOs -----------------------------------------------------------

    // Source FBO for the current pass
    ofFbo read;

    // Destination FBO for the current pass
    ofFbo write;

    // Allocation and resize -------------------------------------------------

    // Allocate both read and write with the same settings
    void allocate(const ofFbo::Settings & s) {
        read.allocate(s);
        write.allocate(s);
    }

    // Operations ------------------------------------------------------------

    // Clear both FBOs to the given color (all color attachments)
    void clear(ofFloatColor c = ofFloatColor(0, 0, 0, 0)) {
        auto clr = [&](ofFbo & f) {
            if (!f.isAllocated()) return;
            f.begin();
            int n = f.getNumTextures(); // number of color attachments
            if (n <= 1) {
                const GLenum b0 = GL_COLOR_ATTACHMENT0;
                glDrawBuffers(1, &b0);
            } else if (n == 2) {
                static const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
                glDrawBuffers(2, bufs);
            } else {
                std::vector<GLenum> bufs(n);
                for (int i = 0; i < n; ++i)
                    bufs[i] = GL_COLOR_ATTACHMENT0 + i;
                glDrawBuffers(n, bufs.data());
            }
            ofClear(c);
            f.end();
        };
        clr(read);
        clr(write);
    }

    // Swap read and write so the newly written buffer becomes the new read
    void swap() { std::swap(read, write); }

    // Convenience checks ----------------------------------------------------

    // True when both FBOs are allocated and have nonzero size
    bool isAllocated() const {
        return read.isAllocated() && write.isAllocated()
            && read.getWidth() > 0 && read.getHeight() > 0
            && write.getWidth() > 0 && write.getHeight() > 0;
    }
};