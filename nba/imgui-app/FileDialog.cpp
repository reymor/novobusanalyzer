#include "FileDialog.h"

#include <imgui.h>

#include <cstdio>

#include <algorithm>
#include <cctype>
#include <system_error>

namespace {

std::string lowercase(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) {
                   return static_cast<char>(std::tolower(c));
                 });
  return text;
}

}  // namespace

void FileDialog::open(const std::string& title, bool save,
                      const std::vector<std::string>& extensions,
                      const std::string& initial_path, Callback callback) {
  title_ = title;
  save_ = save;
  extensions_ = extensions;
  filename_.clear();
  error_.clear();
  callback_ = std::move(callback);
  open_ = true;
  just_opened_ = true;

  std::error_code error;
  std::filesystem::path path(initial_path);
  if (!initial_path.empty() && std::filesystem::is_regular_file(path, error)) {
    directory_ = path.parent_path();
    if (save_) {
      filename_ = path.filename().string();
    }
  } else if (!initial_path.empty() &&
             std::filesystem::is_directory(path, error)) {
    directory_ = path;
  } else {
    directory_ = std::filesystem::current_path(error);
  }
  if (error || directory_.empty()) {
    directory_ = std::filesystem::current_path(error);
  }
  refresh();
}

void FileDialog::refresh() {
  entries_.clear();
  error_.clear();

  std::error_code error;
  std::filesystem::directory_iterator iterator(directory_, error);
  if (error) {
    error_ = "Cannot read directory: " + error.message();
    return;
  }

  for (const auto& entry : iterator) {
    const std::string name = entry.path().filename().string();
    if (name.empty() || name.front() == '.') {
      continue;
    }
    std::error_code type_error;
    if (entry.is_directory(type_error)) {
      entries_.push_back({name, true});
    } else if (entry.is_regular_file(type_error) && matches(name)) {
      entries_.push_back({name, false});
    }
  }

  std::sort(entries_.begin(), entries_.end(),
            [](const Entry& left, const Entry& right) {
              if (left.directory != right.directory) {
                return left.directory;
              }
              return lowercase(left.name) < lowercase(right.name);
            });
}

bool FileDialog::matches(const std::string& name) const {
  if (extensions_.empty()) {
    return true;
  }
  const std::string lowered = lowercase(name);
  for (const auto& extension : extensions_) {
    if (lowered.size() >= extension.size() &&
        lowered.compare(lowered.size() - extension.size(), extension.size(),
                        lowercase(extension)) == 0) {
      return true;
    }
  }
  return false;
}

void FileDialog::accept() {
  if (filename_.empty()) {
    error_ = "Choose a file name.";
    return;
  }
  const std::filesystem::path path = directory_ / filename_;
  std::error_code error;
  if (!save_ && !std::filesystem::is_regular_file(path, error)) {
    error_ = "File does not exist.";
    return;
  }
  const std::string result = path.string();
  open_ = false;
  ImGui::CloseCurrentPopup();
  if (callback_) {
    callback_(result);
  }
}

void FileDialog::cancel() {
  open_ = false;
  ImGui::CloseCurrentPopup();
}

void FileDialog::draw() {
  if (!open_) {
    return;
  }
  if (just_opened_) {
    ImGui::OpenPopup("##file_dialog");
    just_opened_ = false;
  }

  ImGui::SetNextWindowSize(ImVec2(680, 480), ImGuiCond_Appearing);
  if (!ImGui::BeginPopupModal("##file_dialog", nullptr,
                              ImGuiWindowFlags_NoSavedSettings)) {
    return;
  }

  ImGui::TextUnformatted(title_.c_str());
  ImGui::Separator();

  if (ImGui::Button("Up")) {
    directory_ = directory_.parent_path();
    refresh();
  }
  ImGui::SameLine();
  ImGui::TextWrapped("%s", directory_.string().c_str());

  ImGui::BeginChild("##entries", ImVec2(0, 320), true);
  for (const auto& entry : entries_) {
    const std::string label =
        entry.directory ? entry.name + "/" : entry.name;
    const bool selected = !entry.directory && filename_ == entry.name;
    if (ImGui::Selectable(label.c_str(), selected,
                          ImGuiSelectableFlags_AllowDoubleClick)) {
      if (entry.directory) {
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
          directory_ /= entry.name;
          refresh();
          filename_.clear();
        }
      } else {
        filename_ = entry.name;
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
          accept();
        }
      }
    }
  }
  ImGui::EndChild();

  char name[512] = {};
  std::snprintf(name, sizeof(name), "%s", filename_.c_str());
  ImGui::SetNextItemWidth(-80);
  if (ImGui::InputText("File", name, sizeof(name),
                       ImGuiInputTextFlags_EnterReturnsTrue)) {
    filename_ = name;
    accept();
  } else {
    filename_ = name;
  }

  if (!error_.empty()) {
    ImGui::TextColored(ImVec4(0.8F, 0.2F, 0.2F, 1.0F), "%s", error_.c_str());
  }

  if (ImGui::Button(save_ ? "Save" : "Open", ImVec2(120, 0))) {
    accept();
  }
  ImGui::SameLine();
  if (ImGui::Button("Cancel", ImVec2(120, 0))) {
    cancel();
  }

  ImGui::EndPopup();
}
