#include "ui/main_window.hpp"

#include <epoxy/gl.h>
// Has to follow the OpenGL loader.
#include <GLFW/glfw3.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>
#include <imgui.h>

#include <stdexcept>
#include <string>

#include "ui/theme.hpp"

namespace specan {
namespace {

constexpr const char* GLSL_VERSION = "#version 330 core";
// Longest time without a new frame, for animations such as a blinking cursor.
constexpr double IDLE_SECONDS = 0.1;

[[noreturn]] void fail(const std::string& operation) {
    const char* reason = nullptr;
    glfwGetError(&reason);
    throw std::runtime_error("could not " + operation + ": " +
                             (reason != nullptr ? reason : "unknown reason"));
}

} // namespace

struct MainWindow::Library {
    Library() {
        if (glfwInit() == GLFW_FALSE) {
            fail("access the display");
        }
    }
    ~Library() {
        glfwTerminate();
    }

    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
};

MainWindow::MainWindow(const char* title, int width, int height)
    : library_(std::make_unique<Library>()) {
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    window_ = glfwCreateWindow(width, height, title, nullptr, nullptr);
    if (window_ == nullptr) {
        fail("open a window");
    }
    glfwMakeContextCurrent(window_);
    glfwSwapInterval(1);
    scale_ = ImGui_ImplGlfw_GetContentScaleForWindow(window_);

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    theme::apply(scale_);
    ImGui_ImplGlfw_InitForOpenGL(window_, true);
    ImGui_ImplOpenGL3_Init(GLSL_VERSION);
}

MainWindow::~MainWindow() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window_);
}

void MainWindow::run(const std::function<void(float scale)>& draw) {
    while (glfwWindowShouldClose(window_) == GLFW_FALSE) {
        glfwWaitEventsTimeout(IDLE_SECONDS);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        draw(scale_);
        ImGui::Render();

        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(window_, &width, &height);
        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window_);
    }
}

void MainWindow::wake() {
    glfwPostEmptyEvent();
}

} // namespace specan
