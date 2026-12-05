// Dear ImGui trace-view prototype.
//
// Standalone SDL2/OpenGL3 application used to compare ImGui's immediate-mode
// table rendering with the Qt model/view implementation. It is not part of the
// shipping application.

#include <SDL.h>
#include <SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl2.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "nba/io/trace_reader.h"

namespace {

struct Options {
  std::string trace;
  std::string screenshot;
  std::string filter;
  int stress = 0;
  int screenshotFrames = 30;
  int duration_seconds = 0;
  bool vsync = true;
};

Options parseOptions(int argc, char* argv[]) {
  Options options;
  for (int i = 1; i < argc; ++i) {
    const std::string argument = argv[i];
    if (argument == "--trace" && i + 1 < argc) {
      options.trace = argv[++i];
    } else if (argument == "--screenshot" && i + 1 < argc) {
      options.screenshot = argv[++i];
    } else if (argument == "--filter" && i + 1 < argc) {
      options.filter = argv[++i];
    } else if (argument == "--stress" && i + 1 < argc) {
      options.stress = std::atoi(argv[++i]);
    } else if (argument == "--frames" && i + 1 < argc) {
      options.screenshotFrames = std::atoi(argv[++i]);
    } else if (argument == "--duration" && i + 1 < argc) {
      options.duration_seconds = std::atoi(argv[++i]);
    } else if (argument == "--no-vsync") {
      options.vsync = false;
    }
  }
  return options;
}

void formatId(const nba::bus::CanFrame& frame, char* buffer,
              std::size_t size) {
  std::snprintf(buffer, size, "0x%0*X", frame.isExtended() ? 8 : 3, frame.id);
}

void formatData(const nba::bus::CanFrame& frame, char* buffer,
                std::size_t size) {
  std::size_t offset = 0;
  buffer[0] = '\0';
  for (std::uint8_t i = 0; i < frame.length() && offset + 3 < size; ++i) {
    offset += static_cast<std::size_t>(std::snprintf(
        buffer + offset, size - offset, i == 0 ? "%02X" : " %02X",
        frame.data[i]));
  }
}

bool saveScreenshot(const std::string& path, int width, int height) {
  std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height *
                                    3);
  glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());

  std::vector<unsigned char> flipped(pixels.size());
  const std::size_t row = static_cast<std::size_t>(width) * 3;
  for (int y = 0; y < height; ++y) {
    std::memcpy(flipped.data() + static_cast<std::size_t>(y) * row,
                pixels.data() + static_cast<std::size_t>(height - 1 - y) * row,
                row);
  }

  SDL_Surface* surface = SDL_CreateRGBSurfaceFrom(
      flipped.data(), width, height, 24, static_cast<int>(row), 0x0000FF,
      0x00FF00, 0xFF0000, 0);
  if (surface == nullptr) {
    return false;
  }
  const bool saved = SDL_SaveBMP(surface, path.c_str()) == 0;
  SDL_FreeSurface(surface);
  return saved;
}

}  // namespace

int main(int argc, char* argv[]) {
  const Options options = parseOptions(argc, argv);
  if (options.trace.empty()) {
    std::cerr << "usage: imgui_trace --trace <file.asc|file.blf> "
                 "[--stress N] [--filter text] [--screenshot file.bmp] "
                 "[--frames N] [--no-vsync]\n";
    return 1;
  }

  std::vector<nba::bus::CanFrame> frames;
  std::string error;
  if (!nba::io::loadTrace(options.trace, frames, &error)) {
    std::cerr << "trace: " << error << '\n';
    return 2;
  }
  if (options.stress > 0 && !frames.empty()) {
    std::vector<nba::bus::CanFrame> stressed;
    stressed.reserve(static_cast<std::size_t>(options.stress));
    while (stressed.size() < static_cast<std::size_t>(options.stress)) {
      stressed.push_back(frames[stressed.size() % frames.size()]);
    }
    frames = std::move(stressed);
  }

  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
    std::cerr << "SDL_Init: " << SDL_GetError() << '\n';
    return 3;
  }

  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);

  SDL_Window* window = SDL_CreateWindow(
      "Novo Bus Analyzer - ImGui trace prototype", SDL_WINDOWPOS_CENTERED,
      SDL_WINDOWPOS_CENTERED, 1400, 800, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
  if (window == nullptr) {
    std::cerr << "SDL_CreateWindow: " << SDL_GetError() << '\n';
    SDL_Quit();
    return 4;
  }

  SDL_GLContext gl_context = SDL_GL_CreateContext(window);
  if (gl_context == nullptr) {
    std::cerr << "SDL_GL_CreateContext: " << SDL_GetError() << '\n';
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 5;
  }
  SDL_GL_SetSwapInterval(options.vsync ? 1 : 0);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImGui_ImplSDL2_InitForOpenGL(window, gl_context);
  ImGui_ImplOpenGL3_Init("#version 130");

  char filter[128] = {};
  std::strncpy(filter, options.filter.c_str(), sizeof(filter) - 1);

  std::vector<std::size_t> visible;
  std::string active_filter = "\x01";  // force the first build
  bool auto_scroll = true;
  bool paused = false;
  int rendered_frames = 0;
  const auto started = std::chrono::steady_clock::now();

  bool running = true;
  while (running) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      ImGui_ImplSDL2_ProcessEvent(&event);
      if (event.type == SDL_QUIT ||
          (event.type == SDL_WINDOWEVENT &&
           event.window.event == SDL_WINDOWEVENT_CLOSE)) {
        running = false;
      }
    }

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();

    {
      const ImGuiViewport* viewport = ImGui::GetMainViewport();
      ImGui::SetNextWindowPos(viewport->WorkPos);
      ImGui::SetNextWindowSize(viewport->WorkSize);
      ImGui::Begin("Trace", nullptr,
                   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                       ImGuiWindowFlags_NoMove |
                       ImGuiWindowFlags_NoBringToFrontOnFocus);

      ImGui::Text("%zu frames", frames.size());
      ImGui::SameLine();
      ImGui::Text("| %.1f FPS", ImGui::GetIO().Framerate);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(200);
      ImGui::InputTextWithHint("##filter", "filter id (hex)", filter,
                               sizeof(filter));
      ImGui::SameLine();
      ImGui::Checkbox("Auto-scroll", &auto_scroll);
      ImGui::SameLine();
      ImGui::Checkbox("Pause", &paused);

      if (active_filter != filter) {
        active_filter = filter;
        visible.clear();
        for (std::size_t i = 0; i < frames.size(); ++i) {
          if (active_filter.empty()) {
            visible.push_back(i);
            continue;
          }
          char id[16];
          formatId(frames[i], id, sizeof(id));
          if (std::strstr(id, active_filter.c_str()) != nullptr) {
            visible.push_back(i);
          }
        }
      }

      if (ImGui::BeginTable("frames", 7,
                            ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
                                ImGuiTableFlags_BordersOuter |
                                ImGuiTableFlags_Resizable |
                                ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthStretch,
                                1.0F);
        ImGui::TableSetupColumn("Ch", ImGuiTableColumnFlags_WidthStretch,
                                0.4F);
        ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthStretch,
                                1.2F);
        ImGui::TableSetupColumn("DLC", ImGuiTableColumnFlags_WidthStretch,
                                0.5F);
        ImGui::TableSetupColumn("Data", ImGuiTableColumnFlags_WidthStretch,
                                6.0F);
        ImGui::TableSetupColumn("Dir", ImGuiTableColumnFlags_WidthStretch,
                                0.5F);
        ImGui::TableSetupColumn("FD", ImGuiTableColumnFlags_WidthStretch,
                                0.3F);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(visible.size()));
        while (clipper.Step()) {
          for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
            const nba::bus::CanFrame& frame = frames[visible[row]];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%.6f",
                        static_cast<double>(frame.timestamp_ns) / 1e9);
            ImGui::TableNextColumn();
            ImGui::Text("%u", frame.channel);
            ImGui::TableNextColumn();
            char id[16];
            formatId(frame, id, sizeof(id));
            ImGui::TextUnformatted(id);
            ImGui::TableNextColumn();
            ImGui::Text("%u", frame.length());
            ImGui::TableNextColumn();
            char data[3 * 64 + 1];
            formatData(frame, data, sizeof(data));
            ImGui::TextUnformatted(data);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(frame.direction == nba::bus::CanDirection::Tx
                                       ? "Tx"
                                       : "Rx");
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(frame.fd ? "FD" : "");
          }
        }
        if (auto_scroll && !paused) {
          ImGui::SetScrollHereY(1.0f);
        }
        ImGui::EndTable();
      }
      ImGui::End();
    }

    ImGui::Render();
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window, &width, &height);
    glViewport(0, 0, width, height);
    glClearColor(0.12F, 0.12F, 0.12F, 1.0F);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    SDL_GL_SwapWindow(window);

    ++rendered_frames;
    if (options.duration_seconds > 0) {
      const auto elapsed = std::chrono::steady_clock::now() - started;
      if (elapsed >= std::chrono::seconds(options.duration_seconds)) {
        running = false;
      }
    }
    if (!options.screenshot.empty() &&
        rendered_frames >= options.screenshotFrames) {
      if (!saveScreenshot(options.screenshot, width, height)) {
        std::cerr << "screenshot failed\n";
      }
      running = false;
    }
  }

  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplSDL2_Shutdown();
  ImGui::DestroyContext();
  SDL_GL_DeleteContext(gl_context);
  SDL_DestroyWindow(window);
  SDL_Quit();

  if (options.duration_seconds > 0) {
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started)
            .count();
    std::cout << rendered_frames << " frames in " << seconds << " s ("
              << (seconds > 0.0 ? rendered_frames / seconds : 0.0)
              << " FPS)\n";
  }
  return 0;
}
