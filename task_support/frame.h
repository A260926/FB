#ifndef TASK_FRAME_H
#define TASK_FRAME_H
#include "imgui.h"
#include "imgui_internal.h"
#include <functional>
struct TaskApp {
    TaskApp() {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(800, 600);
        io.DeltaTime = 1.0f / 60.0f;
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        unsigned char* pixels = nullptr;
        int width = 0, height = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
        io.Fonts->SetTexID((ImTextureID)1);
    }
    ~TaskApp() { ImGui::DestroyContext(); }
    void frame(const std::function<void()>& submit) {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(780, 580), ImGuiCond_Always);
        ImGui::Begin("Properties", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize);
        submit();
        ImGui::End();
        ImGui::Render();
    }
};
#endif
