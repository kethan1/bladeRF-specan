#pragma once

#include <functional>
#include <memory>

struct GLFWwindow;

namespace specan {

// The application's window with an OpenGL context and Dear ImGui on top.
class MainWindow {
  public:
    MainWindow(const char* title, int width, int height);
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    // Draws a frame whenever something happens until the window is closed.
    void run(const std::function<void(float scale)>& draw);

    // Has a new frame drawn. Can be called from any thread while a window exists.
    static void wake();

  private:
    struct Library;

    std::unique_ptr<Library> library_;
    GLFWwindow* window_;
    float scale_ = 1.0F;
};

} // namespace specan
