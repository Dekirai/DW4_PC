#include "cloud_backup_panel.hpp"

#include "online/api.hpp"
#include "online/cpu_gate.hpp"
#include "online/server_config.hpp"
#include "online/token_store.hpp"

#include "app_paths.hpp"
#include "host_view.hpp"

#include "dw4/save_import.hpp"

#include <imgui.h>

#include <algorithm>
#include <utility>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dw4::game {

namespace {
std::string server_key(const online::ServerEndpoint& endpoint) { return endpoint.host + ":" + std::to_string(endpoint.port); }

// "2026-10-30T10:00:00.123Z" -> "2026-10-30 10:00 UTC".
std::string when(const std::string& iso) {
    if (iso.size() < 16) return iso;
    return iso.substr(0, 10) + " " + iso.substr(11, 5) + " UTC";
}

void wrapped_colored(const ImVec4& color, const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}
} // namespace

CloudBackupPanel::CloudBackupPanel(std::filesystem::path online_folder, std::string client_version, int protocol)
    : folder_(std::move(online_folder)), version_(std::move(client_version)), protocol_(protocol),
      refusal_(online::cloud_refusal().value_or(std::string())) {}

CloudBackupPanel::~CloudBackupPanel() = default;

void CloudBackupPanel::set_test(const std::string& account, const std::string& password, const std::string& action) {
    std::snprintf(account_, sizeof account_, "%s", account.c_str());
    std::snprintf(password_, sizeof password_, "%s", password.c_str());
    remember_ = false;
    test_login_ = true;
    test_action_ = action;
    test_stage_ = 1;
}

void CloudBackupPanel::test_report() {
    if (test_stage_ == 1 && login_id_ == 0 && (logged_in_ || !login_message_.empty())) {
        std::printf("cloud backup test: %s\n", logged_in_ ? ("logged in as " + account_name_).c_str() : ("not logged in: " + login_message_).c_str());
        std::fflush(stdout);
        test_stage_ = 2;
    }
    if (test_stage_ == 3 && cloud_ && !cloud_->message().empty())
        test_message_ = (cloud_->message_is_error() ? "failed: " : "answer: ") + cloud_->message();
    if (test_stage_ == 3 && cloud_ && cloud_->busy() == online::cloud::CloudBackup::Busy::none) {
        std::printf("cloud backup test: %s\n", test_message_.empty() ? "answer: (none)" : test_message_.c_str());
        std::fflush(stdout);
        test_stage_ = 4;
    }
}

void CloudBackupPanel::ensure_worker() {
    if (http_) return;
    http_ = std::make_unique<online::HttpWorker>(online::server_endpoint(), "DW4_PC/" + version_);
    online::cloud::CloudBackup::Config config;
    config.submit = [http = http_.get()](online::HttpRequest request) { return http->submit(std::move(request)); };
    config.client_version = version_;
    // (The game's name, as the Online screens send it: the PC's own name is
    // not sent to the server, where it would stay in the backup's history.)
    config.device = online::kDeviceName;
    cloud_ = std::make_unique<online::cloud::CloudBackup>(std::move(config));
}

void CloudBackupPanel::log_in() {
    // (No worker, no request where this build has no transport.)
    if (!refusal_.empty()) {
        login_message_ = refusal_;
        return;
    }
    ensure_worker();
    std::string account = account_;
    for (auto& c : account) c = c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
    if (account.empty()) {
        login_message_ = "Enter your account name.";
        return;
    }
    const auto server = server_key(http_->endpoint());
    // A remembered login of this account (Online rooms or this panel) first.
    if (!*password_)
        if (const auto token = online::load_token(folder_, server, account)) {
            http_->set_token(*token);
            account_name_ = account;
            logged_in_ = true;
            token_from_store_ = true;
            login_message_.clear();
            cloud_->refresh();
            return;
        }
    if (!*password_) {
        login_message_ = "Enter the password (" + std::string(kThisMachine) + " has no remembered login for " + account + ").";
        return;
    }
    login_id_ = http_->submit(online::api::login_request(account, password_, version_, protocol_));
    login_message_ = "Logging in...";
    account_name_ = account;
}

void CloudBackupPanel::log_out(bool forget) {
    if (forget && !account_name_.empty()) online::forget_token(folder_, account_name_);
    logged_in_ = false;
    token_from_store_ = false;
    confirm_ = 0;
    if (http_) http_->set_token({});
    // A fresh controller: nothing of the last account's backup stays shown.
    http_.reset();
    cloud_.reset();
}

void CloudBackupPanel::poll() {
    if (!http_) return;
    while (auto done = http_->poll()) {
        const auto& [id, response] = *done;
        if (id == login_id_) {
            login_id_ = 0;
            const auto login = online::api::parse_login(response);
            std::memset(password_, 0, sizeof password_);
            if (!login) {
                login_message_ = "Login failed: " + online::api::problem_text(response);
                continue;
            }
            if (!login->account.empty()) account_name_ = login->account;
            http_->set_token(login->token);
            if (remember_ && online::tokens_remembered() && !online::save_token(folder_, server_key(http_->endpoint()), account_name_, login->token))
                login_message_ = "Logged in (the login could not be remembered).";
            else
                login_message_.clear();
            logged_in_ = true;
            token_from_store_ = false;
            cloud_->refresh();
            continue;
        }
        if (cloud_) cloud_->on_response(id, response);
    }
    if (cloud_ && cloud_->last_status() == 401 && logged_in_) {
        const bool forget = token_from_store_;
        log_out(forget);
        login_message_ = "The login is no longer valid; log in again.";
    }
}

CloudBackupPanel::View CloudBackupPanel::view() {
    poll();
    View v;
    v.logged_in = logged_in_;
    v.account = account_name_;
    v.logging_in = login_id_ != 0;
    v.busy = cloud_ && cloud_->busy() != online::cloud::CloudBackup::Busy::none;
    v.known = cloud_ && cloud_->known();
    v.overview = cloud_ && cloud_->overview() ? &*cloud_->overview() : nullptr;
    if (cloud_) {
        v.message = cloud_->message();
        v.message_error = cloud_->message_is_error();
    }
    v.login_message = login_message_;
    v.typed_account = account_;
    v.password_typed = password_[0] != 0;
    v.remember = remember_;
    return v;
}

void CloudBackupPanel::set_account(const std::string& account) { std::snprintf(account_, sizeof account_, "%s", account.c_str()); }

void CloudBackupPanel::set_password(const std::string& password) { std::snprintf(password_, sizeof password_, "%s", password.c_str()); }

void CloudBackupPanel::set_remember(bool remember) { remember_ = remember; }

void CloudBackupPanel::request_login() {
    if (login_id_ == 0) log_in();
}

void CloudBackupPanel::request_logout(bool forget) { log_out(forget); }

void CloudBackupPanel::request_refresh() {
    if (cloud_ && cloud_->busy() == online::cloud::CloudBackup::Busy::none) {
        confirm_ = 0;
        cloud_->refresh();
    }
}

void CloudBackupPanel::request_upload(const save::CardStore& store) {
    if (!cloud_ || cloud_->busy() != online::cloud::CloudBackup::Busy::none) return;
    if (const auto local = store.read(0)) cloud_->upload(*local);
}

void CloudBackupPanel::request_download(int revision, const save::CardStore& store) {
    if (cloud_ && cloud_->busy() == online::cloud::CloudBackup::Busy::none) cloud_->download(revision, store, save::backup_folder(store));
}

void CloudBackupPanel::request_restore(int revision) {
    if (cloud_ && cloud_->busy() == online::cloud::CloudBackup::Busy::none) cloud_->restore(revision);
}

void CloudBackupPanel::test_step(const save::CardStore& store) {
    if (!refusal_.empty()) return;
    poll();
    if (std::exchange(test_login_, false)) log_in();
    test_report();
    if (test_action_.empty() || !cloud_ || !cloud_->known() || cloud_->busy() != online::cloud::CloudBackup::Busy::none) return;
    const auto action = std::exchange(test_action_, std::string());
    std::printf("cloud backup test: %s\n", action.c_str());
    std::fflush(stdout);
    test_stage_ = 3;
    if (action == "upload") {
        if (const auto local = store.read(0)) cloud_->upload(*local);
    } else if (action == "download" && cloud_->overview()) {
        cloud_->download(0, store, save::backup_folder(store));
    }
}

void CloudBackupPanel::draw(const save::CardStore& store, bool available) {
    ImGui::SeparatorText("Cloud backup (online account)");
    if (!refusal_.empty()) {
        ImGui::TextWrapped("%s", refusal_.c_str());
        return;
    }
    poll();
    if (!available) {
        ImGui::TextWrapped("Not while you play online: the cloud backup is your local save's. Leave the room or session first.");
        return;
    }
    if (std::exchange(test_login_, false)) log_in();
    test_report();
    ImGui::PushTextWrapPos(0.0f);
    if (!logged_in_) {
        ImGui::TextDisabled("One backup of your local save per online account, plus its five earlier revisions.");
        // (220 px at the menus' 1x; FontScaleDpi is their scale, host_view.hpp.)
        const float field = 220.0f * ImGui::GetStyle().FontScaleDpi;
        ImGui::SetNextItemWidth(field);
        ImGui::InputText("Account##cloud", account_, sizeof account_);
        ImGui::SetNextItemWidth(field);
        ImGui::InputText("Password##cloud", password_, sizeof password_, ImGuiInputTextFlags_Password);
        if (online::tokens_remembered()) ImGui::Checkbox("Remember me##cloud", &remember_);
        ImGui::BeginDisabled(login_id_ != 0);
        if (ImGui::Button("Log in##cloud")) log_in();
        ImGui::EndDisabled();
        ImGui::TextDisabled("(Without a password a remembered login of %s is used.)", kThisMachine);
        if (!login_message_.empty()) ImGui::TextWrapped("%s", login_message_.c_str());
        ImGui::PopTextWrapPos();
        return;
    }
    ImGui::Text("Logged in as %s", account_name_.c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton("Log out##cloud")) {
        log_out(false);
        ImGui::PopTextWrapPos();
        return;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Forget this login##cloud")) {
        log_out(true);
        ImGui::PopTextWrapPos();
        return;
    }
    if (!login_message_.empty()) ImGui::TextDisabled("%s", login_message_.c_str());
    auto& cloud = *cloud_;
    const bool busy = cloud.busy() != online::cloud::CloudBackup::Busy::none;
    ImGui::BeginDisabled(busy);
    if (ImGui::Button("Refresh##cloud")) {
        confirm_ = 0;
        cloud.refresh();
    }
    ImGui::EndDisabled();
    if (busy) {
        ImGui::SameLine();
        ImGui::TextDisabled("Working...");
    }

    // The cloud side.
    const auto& overview = cloud.overview();
    if (overview) {
        const auto& latest = overview->latest;
        ImGui::Text("Latest backup: revision %d, %s", latest.revision, when(latest.uploaded_at).c_str());
        ImGui::TextDisabled("    from %s%s, %lld bytes", latest.device.empty() ? "an unnamed PC" : latest.device.c_str(),
                            latest.client_version.empty() ? "" : (" (" + latest.client_version + ")").c_str(), (long long)latest.size);
        for (const auto& box : overview->boxes)
            ImGui::TextDisabled("    Box %d: %s", box.box + 1,
                                box.used ? (box.player_name + " - " + save::form_label(box.digimon) + " Lv " + std::to_string(box.level)).c_str()
                                         : "(empty)");
        ImGui::BeginDisabled(busy);
        if (ImGui::Button("Download into my save (slot A)##cloud")) {
            confirm_ = 2;
            confirm_revision_ = 0;
        }
        ImGui::EndDisabled();
        if (!overview->history.empty() && ImGui::TreeNodeEx("Earlier revisions##cloud", f1_tree_flags())) {
            for (const auto& h : overview->history) {
                ImGui::PushID(h.revision);
                ImGui::Text("Revision %d, %s from %s", h.revision, when(h.uploaded_at).c_str(), h.device.empty() ? "an unnamed PC" : h.device.c_str());
                ImGui::SameLine();
                ImGui::BeginDisabled(busy);
                if (ImGui::SmallButton("Download")) {
                    confirm_ = 2;
                    confirm_revision_ = h.revision;
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("Make it the latest")) {
                    confirm_ = 3;
                    confirm_revision_ = h.revision;
                }
                ImGui::EndDisabled();
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
    } else if (cloud.known()) {
        ImGui::TextDisabled("There is no cloud backup yet.");
    }

    // The local side (what an upload would send).
    const auto local = store.read(0);
    ImGui::Text("%s's save (slot A): %s", kThisMachineStart, local ? store.describe(0).c_str() : "none");
    if (local)
        if (const auto boxes = save::summarize_save(*local))
            for (std::size_t i = 0; i < boxes->size(); ++i) ImGui::TextDisabled("    Box %zu: %s", i + 1, save::describe_box((*boxes)[i]).c_str());
    ImGui::BeginDisabled(busy || !local || !cloud.known());
    if (ImGui::Button("Upload this save as the cloud backup##cloud")) confirm_ = 1;
    ImGui::EndDisabled();

    // (Test runs: the action of DW4_MENU_CLOUD once the backup was read.)
    if (!test_action_.empty() && cloud.known() && !busy) {
        const auto action = std::exchange(test_action_, std::string());
        std::printf("cloud backup test: %s\n", action.c_str());
        std::fflush(stdout);
        test_stage_ = 3;
        if (action == "upload" && local) cloud.upload(*local);
        else if (action == "download" && overview) cloud.download(0, store, save::backup_folder(store));
    }
    // Every overwrite is asked for.
    if (confirm_) {
        std::string question;
        if (confirm_ == 1)
            question = overview ? "Replace the cloud backup (revision " + std::to_string(overview->latest.revision) +
                                      ") with " + kThisMachine + "'s save? The replaced one stays as an earlier revision."
                                : std::string("Upload ") + kThisMachine + "'s save as your first cloud backup?";
        else if (confirm_ == 2)
            question = "Replace " + std::string(kThisMachine) + "'s save with cloud revision " +
                       std::to_string(confirm_revision_ ? confirm_revision_ : overview ? overview->latest.revision : 0) +
                       "? The current save is copied to " + save::backup_folder(store).generic_string() + " first.";
        else
            question = "Make revision " + std::to_string(confirm_revision_) + " the latest cloud backup again (on the server only)?";
        wrapped_colored(ImVec4(1, 0.85f, 0.3f, 1), question);
        ImGui::BeginDisabled(busy);
        if (ImGui::Button("Yes##cloudconfirm")) {
            if (confirm_ == 1 && local) cloud.upload(*local);
            else if (confirm_ == 2) cloud.download(confirm_revision_, store, save::backup_folder(store));
            else if (confirm_ == 3) cloud.restore(confirm_revision_);
            confirm_ = 0;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("No##cloudconfirm")) confirm_ = 0;
    }
    if (!cloud.message().empty()) {
        if (cloud.message_is_error()) wrapped_colored(ImVec4(1, 0.5f, 0.4f, 1), cloud.message());
        else ImGui::TextWrapped("%s", cloud.message().c_str());
    }
    ImGui::PopTextWrapPos();
}

} // namespace dw4::game
