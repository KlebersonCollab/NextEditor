#include "platform/host.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <imgui.h>

int main(int argc, char** argv) {
    next::Host::Options options;
    options.width = 960;
    options.height = 600;
    int maxFrames = 0;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--hidden") == 0) {
            options.hidden = true;
        } else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            maxFrames = std::atoi(argv[++i]);
        }
    }

    next::Host host;
    if (!host.Open(options, {})) {
        std::fprintf(stderr, "Failed to open SDL3 + OpenGL3 host\n");
        return 1;
    }
    host.SetTitle("NextEditor (Linux Host — SDL3 + OpenGL3)");

    int frame = 0;
    host.Run([&]() {
        ++frame;
        ImGui::SetNextWindowPos(ImVec2(24, 24), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(520, 220), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("NextEditor Linux Host")) {
            ImGui::Text("Backend: SDL3 + OpenGL3");
            ImGui::Text("GPU: %s", host.GraphicsCard().c_str());
            ImGui::Text("Scale: %.2f", host.Scale());
            ImGui::Text("Frame: %d", frame);
            if (ImGui::Button("Close")) host.RequestClose(false);
        }
        ImGui::End();

        if (maxFrames > 0 && frame >= maxFrames) {
            host.CloseNow();
        }
    });

    std::printf("OK frames=%d gpu=%s scale=%.2f\n", frame, host.GraphicsCard().c_str(), host.Scale());
    return 0;
}
