#ifndef NBA_IMGUI_APP_FILEDIALOG_H_
#define NBA_IMGUI_APP_FILEDIALOG_H_

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Small ImGui file browser used instead of a platform dialog. Keeps the
// application self-contained and consistent on every platform.
class FileDialog {
 public:
  using Callback = std::function<void(const std::string&)>;

  void open(const std::string& title, bool save,
            const std::vector<std::string>& extensions,
            const std::string& initial_path, Callback callback);
  void draw();

  bool isOpen() const { return open_; }

 private:
  struct Entry {
    std::string name;
    bool directory = false;
  };

  void refresh();
  bool matches(const std::string& name) const;
  void accept();
  void cancel();

  bool open_ = false;
  bool save_ = false;
  bool just_opened_ = false;
  std::string title_;
  std::vector<std::string> extensions_;
  std::filesystem::path directory_;
  std::string filename_;
  std::string error_;
  std::vector<Entry> entries_;
  Callback callback_;
};

#endif  // NBA_IMGUI_APP_FILEDIALOG_H_
