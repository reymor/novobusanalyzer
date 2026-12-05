// Novo Bus Analyzer - Dear ImGui application entry point.

#include <SDL.h>
#include <SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl2.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "App.h"

namespace {

struct Options {
  std::string trace;
  std::string database;
  std::string interfaceName;
  std::string log;
  std::string project;
  std::string screenshot;
  double speed = 1.0;
  int screenshotFrames = 0;
  int durationSeconds = 0;
  bool vsync = true;
  bool graph = false;
  bool expand = false;
  bool ig = false;
  bool igRun = false;
  bool diag = false;
  bool noSplash = false;
  std::string diagRequest;
  int igMessage = -1;
};

Options parseOptions(int argc, char* argv[]) {
  Options options;
  for (int i = 1; i < argc; ++i) {
    const std::string argument = argv[i];
    if (argument == "--trace" && i + 1 < argc) {
      options.trace = argv[++i];
    } else if (argument == "--database" && i + 1 < argc) {
      options.database = argv[++i];
    } else if (argument == "--interface" && i + 1 < argc) {
      options.interfaceName = argv[++i];
    } else if (argument == "--log" && i + 1 < argc) {
      options.log = argv[++i];
    } else if (argument == "--project" && i + 1 < argc) {
      options.project = argv[++i];
    } else if (argument == "--screenshot" && i + 1 < argc) {
      options.screenshot = argv[++i];
    } else if (argument == "--speed" && i + 1 < argc) {
      options.speed = std::atof(argv[++i]);
    } else if (argument == "--frames" && i + 1 < argc) {
      options.screenshotFrames = std::atoi(argv[++i]);
    } else if (argument == "--duration" && i + 1 < argc) {
      options.durationSeconds = std::atoi(argv[++i]);
    } else if (argument == "--no-vsync") {
      options.vsync = false;
    } else if (argument == "--graph") {
      options.graph = true;
    } else if (argument == "--expand") {
      options.expand = true;
    } else if (argument == "--ig") {
      options.ig = true;
    } else if (argument == "--ig-run") {
      options.igRun = true;
    } else if (argument == "--diag") {
      options.diag = true;
    } else if (argument == "--no-splash") {
      options.noSplash = true;
    } else if (argument == "--diag-request" && i + 1 < argc) {
      options.diagRequest = argv[++i];
    } else if (argument == "--ig-message" && i + 1 < argc) {
      options.igMessage = std::atoi(argv[++i]);
    }
  }
  return options;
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

std::string preferenceDirectory() {
  char* pref = SDL_GetPrefPath("NovoBusAnalyzer", "NovoBusAnalyzer");
  std::string directory = pref != nullptr ? pref : "./";
  if (pref != nullptr) {
    SDL_free(pref);
  }
  return directory;
}

}  // namespace

int main(int argc, char* argv[]) {
  const Options options = parseOptions(argc, argv);
  const int frame_limit =
      options.screenshotFrames > 0
          ? options.screenshotFrames
          : (!options.screenshot.empty() ? 30 : 0);

  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
    std::cerr << "SDL_Init: " << SDL_GetError() << '\n';
    return 1;
  }

  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);

  SDL_Window* window = SDL_CreateWindow(
      "Novo Bus Analyzer", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
      1400, 850, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
  if (window == nullptr) {
    std::cerr << "SDL_CreateWindow: " << SDL_GetError() << '\n';
    SDL_Quit();
    return 2;
  }

#if defined(NBA_APP_ICON_PATH)
  if (SDL_Surface* icon = SDL_LoadBMP(NBA_APP_ICON_PATH)) {
    SDL_SetWindowIcon(window, icon);
    SDL_FreeSurface(icon);
  }
#endif

  SDL_GLContext gl_context = SDL_GL_CreateContext(window);
  if (gl_context == nullptr) {
    std::cerr << "SDL_GL_CreateContext: " << SDL_GetError() << '\n';
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 3;
  }
  SDL_GL_SetSwapInterval(options.vsync ? 1 : 0);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  io.FontGlobalScale = 1.15F;
  ImGui::StyleColorsDark();
  ImGui::GetStyle().FrameRounding = 4.0F;
  ImGui::GetStyle().WindowRounding = 4.0F;

  const std::string ini_path = preferenceDirectory() + "imgui.ini";
  io.IniFilename = ini_path.c_str();

  ImGui_ImplSDL2_InitForOpenGL(window, gl_context);
  ImGui_ImplOpenGL3_Init("#version 130");

  const auto started = std::chrono::steady_clock::now();
  int rendered_frames = 0;
  bool running = true;

  {
    App app;
    if (!options.log.empty()) {
      app.startLogging(options.log);
    }
    if (!options.project.empty()) {
      app.loadProject(options.project);
    } else {
      if (!options.database.empty()) {
        app.loadDatabase(options.database);
      }
      if (!options.trace.empty()) {
        app.loadTrace(options.trace, options.speed);
      }
      if (!options.interfaceName.empty()) {
        app.connectSocketCan(options.interfaceName);
      }
    }
    if (options.graph) {
      app.setGraphVisible(true);
    }
    if (options.expand) {
      app.expandAllMessages();
    }
    if (options.igMessage >= 0) {
      app.addDatabaseMessageToIg(options.igMessage);
    }
    if (options.igRun) {
      app.enableLastIgMessage();
    }
    if (options.ig) {
      app.setIgVisible(true);
    }
    if (options.diag) {
      app.setDiagnosticsVisible(true);
    }
    if (options.noSplash) {
      app.hideSplash();
    }
    if (!options.diagRequest.empty()) {
      app.sendRawDiagnostic(options.diagRequest);
    }

    while (running) {
      SDL_Event event;
      while (SDL_PollEvent(&event)) {
        ImGui_ImplSDL2_ProcessEvent(&event);
        app.handleEvent(event);
        if (event.type == SDL_QUIT) {
          running = false;
        }
      }
      if (app.quitRequested()) {
        
        running = false;
      }

      ImGui_ImplOpenGL3_NewFrame();
      ImGui_ImplSDL2_NewFrame();
      ImGui::NewFrame();

      app.draw();

      ImGui::Render();
      int width = 0;
      int height = 0;
      SDL_GetWindowSize(window, &width, &height);
      glViewport(0, 0, width, height);
      glClearColor(0.10F, 0.10F, 0.11F, 1.0F);
      glClear(GL_COLOR_BUFFER_BIT);
      ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
      SDL_GL_SwapWindow(window);

      ++rendered_frames;
      if (options.durationSeconds > 0) {
        const auto elapsed = std::chrono::steady_clock::now() - started;
        if (elapsed >= std::chrono::seconds(options.durationSeconds)) {
          running = false;
        }
      }
      if (frame_limit > 0 && rendered_frames >= frame_limit) {
        if (!options.screenshot.empty() &&
            !saveScreenshot(options.screenshot, width, height)) {
          std::cerr << "screenshot failed\n";
        }
        running = false;
      }
    }
  }

  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplSDL2_Shutdown();
  ImGui::DestroyContext();
  SDL_GL_DeleteContext(gl_context);
  SDL_DestroyWindow(window);
  SDL_Quit();

  if (options.durationSeconds > 0) {
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started)
            .count();
    std::cout << rendered_frames << " frames in " << seconds << " s ("
              << (seconds > 0.0 ? rendered_frames / seconds : 0.0)
              << " FPS)\n";
  }
  return 0;
}
