#include <chrono>
#include <thread>
#include <utility>
#include <filesystem>

#include <SDL3/SDL.h>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include "agr/editor/AndroidExport.hpp"
#include "agr/editor/Production.hpp"
#include "agr/editor/ui/Panels.hpp"

namespace agr::editor {

namespace fs = std::filesystem;

namespace {
constexpr const char* kTargets[] = {"PC (dossier)", "Android : APK de test (debug)", "Android : APK signé (release)", "Android : App Bundle (Google Play)",
                                    "Windows x64 (dossier, .exe)", "Serveur dédié (sans écran ni son)", "Web 2D (HTML et Lua)"};
// Preset target names, in the order of kTargets.
constexpr const char* kTargetNames[] = {"desktop", "android-apk", "android-release-apk", "android-aab", "windows", "server", "web"};
constexpr const char* kTargetDirs[] = {"desktop", "android", "android", "android", "windows", "server", "web"};
constexpr int kWindowsTarget = 4;
constexpr int kServerTarget = 5;
constexpr int kWebTarget = 6;
#if defined(AGR_PLATFORM_ANDROID)
constexpr int kTargetCount = kWebTarget;  // On Android the File menu offers a dedicated ZIP action.
#else
constexpr int kTargetCount = IM_ARRAYSIZE(kTargets);
#endif
}

ExportPanel::~ExportPanel() {
    if (m_thread.joinable()) m_thread.join();  // first: it may start the device log thread
    stopDeviceLog();
}

void ExportPanel::stopDeviceLog() {
    m_deviceLog = false;
    std::thread t;
    {
        std::lock_guard lock(m_deviceLogMutex);  // the export thread may be creating it right now
        t = std::move(m_deviceLogThread);
    }
    if (t.joinable()) t.join();
}

void ExportPanel::start(EditorShared& s, const std::string& editorDirectory) {
    if (m_thread.joinable()) m_thread.join();
    stopDeviceLog();
    {
        std::lock_guard lock(m_mutex);
        m_log.clear();
        m_result.clear();
        m_resultPath.clear();
    }
    m_running = true;
    // The thread works on copies: the editor keeps running meanwhile.
    Project project = s.ctx.project();
    const bool patch = std::exchange(m_patch, false);
    const fs::path patchBase = m_patchBase;
    const fs::path output = patch ? project.root() / "build" / "patches" /
                                        ("patch-" + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                                                                       std::chrono::system_clock::now().time_since_epoch()).count()) + ".agrpak")
                          : m_output.empty() ? project.root() / "build" / kTargetDirs[m_target]
                                             : fs::path(m_output);
    const int target = patch ? -1 : m_target;
    if (patch) {
        std::error_code ec;
        fs::create_directories(output.parent_path(), ec);
    }
    AndroidBuildOptions options;
    options.kind = target == 1 ? AndroidBuildKind::DebugApk : target == 2 ? AndroidBuildKind::ReleaseApk : AndroidBuildKind::ReleaseBundle;
    options.storePassword = m_storePassword;
    options.keyPassword = m_keyPassword;
    const fs::path exeDir = editorDirectory;
    const bool deploy = m_deploy && (target == 1 || target == 2);
    const std::string device = m_device;
    m_thread = std::thread([this, project, output, target, options, exeDir, patchBase, deploy, device] {
        auto log = [this](const std::string& line) {
            std::lock_guard lock(m_mutex);
            m_log.push_back(line);
            if (m_log.size() > 4000) m_log.erase(m_log.begin(), m_log.begin() + 1000);
        };
        Result<ExportReport> report = makeError(Error::Code::Unknown, "not run");
        if (target == -1) {
            report = exportPatch(project, patchBase, output);
        } else if (target == kWebTarget) {
            if (auto result = exportWeb2D(project, exeDir / "editor_resources" / "web", output); !result) {
                report = result.error();
            } else {
                ExportReport web;
                web.output = output;
                report = std::move(web);
            }
        } else if (target == kServerTarget) {
#if defined(_WIN32)
            report = exportDedicatedServer(project, output, exeDir / "agr_player.exe");
#else
            report = exportDedicatedServer(project, output, exeDir / "agr_player");
#endif
        } else if (target == kWindowsTarget) {
            const fs::path player = findWindowsPlayer(exeDir);
            report = player.empty() ? Result<ExportReport>(makeError(Error::Code::NotFound, "Windows player (agr_player.exe) not found"))
                                    : exportDesktop(project, output, player);
        } else if (target == 0) {
#if defined(_WIN32)
            report = exportDesktop(project, output, exeDir / "agr_player.exe");
#else
            report = exportDesktop(project, output, exeDir / "agr_player");
#endif
        } else {
            log("Gradle compile l'application Android ; la première fois, il télécharge ses outils (quelques minutes).");
            const AndroidToolchain tools = findAndroidToolchain(exeDir);
            report = buildAndroid(project, tools, output, options, log);
            if (report && deploy) {
                auto reader = std::make_shared<AndroidLogReader>(tools, device);
                (void)reader->poll();  // marks "now": only the lines of this run are shown
                if (Status st = deployToAndroid(tools, report.value().output, gameManifest(project).packageId, device, log); !st) {
                    report = st.error();
                } else {
                    log("Le jeu tourne sur l'appareil ; son journal s'affiche ci-dessous (« Arrêter le journal » pour le couper).");
                    std::lock_guard threadLock(m_deviceLogMutex);
                    m_deviceLog = true;
                    m_deviceLogThread = std::thread([this, reader, log] {
                        while (m_deviceLog.load()) {
                            for (const std::string& line : reader->poll()) log("[appareil] " + line);
                            for (int i = 0; i < 10 && m_deviceLog.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
                        }
                    });
                }
            }
        }
        std::lock_guard lock(m_mutex);
        m_resultOk = report.ok();
        if (report) {
            for (const std::string& w : report.value().warnings) m_log.push_back("Avertissement : " + w);
            m_resultPath = report.value().output.string();
            m_result = "Export terminé : " + m_resultPath;
        } else {
            m_result = "Échec : " + report.error().message;
        }
        m_running = false;
    });
}

void ExportPanel::draw(EditorShared& s, const std::string& editorDirectory) {
    if (!open) return;
    ImGui::SetNextWindowSize({720, 640}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Exporter le jeu", &open)) {
        ImGui::End();
        return;
    }
    if (!s.ctx.hasProject()) {
        ImGui::End();
        return;
    }
    Project& project = s.ctx.project();
    ProjectSettings& ps = project.settings();
    ExportSettings& x = ps.exportSettings;
    const bool running = m_running.load();
    bool changed = false;
    ImGui::BeginDisabled(running);

    ImGui::SetNextItemWidth(320);
    // Presets: named export configurations (target, settings, output), saved in the project.
    {
        auto& presets = ps.exportPresets;
        ImGui::SetNextItemWidth(220);
        const char* current = m_preset >= 0 && m_preset < static_cast<int>(presets.size()) ? presets[static_cast<usize>(m_preset)].name.c_str() : "(aucun préréglage)";
        if (ImGui::BeginCombo("Préréglage", current)) {
            for (int i = 0; i < static_cast<int>(presets.size()); ++i)
                if (ImGui::Selectable(presets[static_cast<usize>(i)].name.c_str(), i == m_preset)) {
                    m_preset = i;
                    const ExportPreset& pr = presets[static_cast<usize>(i)];  // load it
                    x = pr.settings;
                    for (int t = 0; t < kTargetCount; ++t)
                        if (pr.target == kTargetNames[t]) m_target = t;
                    m_output = pr.output.empty() ? std::string() : (project.root() / pr.output).string();
                    changed = true;
                }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(160);
        ImGui::InputTextWithHint("##presetName", "nom du préréglage", &m_presetName);
        ImGui::SameLine();
        ImGui::BeginDisabled(m_presetName.empty());
        if (ImGui::Button("Enregistrer")) {
            ExportPreset pr;
            pr.name = m_presetName;
            pr.target = kTargetNames[m_target];
            pr.settings = x;
            if (!m_output.empty()) {
                std::error_code ec;
                const fs::path rel = fs::relative(m_output, project.root(), ec);
                pr.output = ec || rel.empty() || rel.native()[0] == '.' ? m_output : rel.generic_string();
            }
            auto it = std::find_if(presets.begin(), presets.end(), [&](const ExportPreset& p) { return p.name == pr.name; });
            if (it != presets.end()) *it = pr;
            else presets.push_back(pr);
            m_preset = static_cast<int>(std::find_if(presets.begin(), presets.end(), [&](const ExportPreset& p) { return p.name == pr.name; }) - presets.begin());
            changed = true;
            s.notify("Préréglage enregistré : " + pr.name + " (agr_editor --project ... --preset \"" + pr.name + "\")");
        }
        ImGui::EndDisabled();
        if (m_preset >= 0 && m_preset < static_cast<int>(presets.size())) {
            ImGui::SameLine();
            if (ImGui::Button("Supprimer le préréglage")) {
                presets.erase(presets.begin() + m_preset);
                m_preset = -1;
                changed = true;
            }
        }
    }
    ImGui::Combo("Cible", &m_target, kTargets, kTargetCount);
    if (m_target == kWebTarget)
        ImGui::TextWrapped("Choisissez un dossier vide. La scène initiale peut inclure des sprites, du texte, des boutons, "
                           "des sons et du Lua compatible Web. Les scripts restent lisibles. Consultez le guide de production.");
    if (m_target == kServerTarget) {
        int tick = static_cast<int>(x.serverTickRate);
        ImGui::SetNextItemWidth(120);
        if (ImGui::InputInt("Mises à jour par seconde", &tick)) {
            x.serverTickRate = static_cast<u32>(std::clamp(tick, 1, 1000));
            changed = true;
        }
        ImGui::TextDisabled("Pour héberger les parties en ligne : sans fenêtre ni son, images et sons laissés de côté ;\nles scripts le savent avec agr.isServer(). Lancer : ./Jeu_Server (ou --server sur un jeu normal).");
    }
    const bool android = m_target >= 1 && m_target <= 3, release = m_target == 2 || m_target == 3;

    ImGui::SeparatorText("Jeu");
    changed |= ImGui::InputText("Nom", &ps.name);
    changed |= ImGui::InputText("Éditeur (organisation)", &x.organization);
    changed |= ImGui::InputText("Version", &x.version);
    int versionCode = static_cast<int>(x.versionCode);
    if (ImGui::InputInt("Code de version", &versionCode)) {
        x.versionCode = static_cast<u32>(std::max(1, versionCode));
        changed = true;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Entier qui doit augmenter à chaque envoi sur Google Play");
    static const char* orientations[] = {"Paysage", "Portrait", "Les deux (capteur)"};
    int orientation = static_cast<int>(x.orientation);
    if (ImGui::Combo("Orientation", &orientation, orientations, 3)) {
        x.orientation = static_cast<ScreenOrientation>(orientation);
        changed = true;
    }
    int fps = static_cast<int>(x.targetFps);
    static const char* fpsModes[] = {"Écran (vsync)", "30 images/s (économie de batterie)", "60 images/s"};
    int fpsIndex = fps == 30 ? 1 : fps == 60 ? 2 : 0;
    if (ImGui::Combo("Cadence", &fpsIndex, fpsModes, 3)) {
        x.targetFps = fpsIndex == 1 ? 30u : fpsIndex == 2 ? 60u : 0u;
        changed = true;
    }
    changed |= ImGui::Checkbox("Garder l'écran allumé", &x.keepScreenOn);
    ImGui::SameLine();
    changed |= ImGui::Checkbox("Bouton Retour : quitter", &x.backQuits);
    if (m_target == 0 || m_target == kWindowsTarget) changed |= ImGui::Checkbox("Archive .zip du dossier (pour le mettre en ligne)", &x.zipPackage);
    ImGui::SeparatorText("Données du jeu");
    changed |= ImGui::Checkbox("Seulement les assets utilisés", &x.onlyUsedAssets);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Les assets atteints depuis les scènes (matériaux, scripts, prefabs, sons...) ; les chemins\n"
                          "construits en jeu (\"assets://niveau\" .. n) sont à ajouter dans « Inclure »");
    changed |= ImGui::InputTextWithHint("Inclure", "levels/*.agrscene, music/**", &x.includeFilter);
    changed |= ImGui::InputTextWithHint("Exclure", "*.psd, sources/**", &x.excludeFilter);
    changed |= ImGui::Checkbox("Un seul fichier (game.agrpak)", &x.dataPack);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Les assets et scènes dans une archive lue sur place, au lieu de fichiers séparés");
    ImGui::BeginDisabled(!x.dataPack);
    ImGui::SameLine();
    changed |= ImGui::Checkbox("Chiffrer (AES-256)", &x.encryptData);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Clé dans keys/data.key (gardez-la : les patchs en ont besoin), intégrée au lecteur exporté.\n"
                          "Empêche de lire ou d'extraire les assets simplement ; pas une protection absolue (la clé est dans le jeu).");
    ImGui::EndDisabled();
    if (ImGui::TreeNode("Patch / DLC")) {
        ImGui::TextWrapped("Un patch contient seulement les fichiers changés depuis un export : déposez-le dans game/patches/ "
                           "(PC), dans user://packs/, ou chargez-le en jeu avec agr.loadPack(uri).");
        ImGui::InputTextWithHint("Base", "chemin de game.agrpak (ou d'un patch précédent)", &m_patchBase);
        ImGui::BeginDisabled(m_patchBase.empty() || m_running.load());
        if (ImGui::Button("Exporter un patch")) {
            m_patch = true;
            start(s, editorDirectory);
        }
        ImGui::EndDisabled();
        ImGui::TreePop();
    }
    ImGui::SeparatorText("Écran de démarrage");
    changed |= ImGui::InputTextWithHint("Image", "assets://splash.png (vide : aucun)", &x.splashImage);
    changed |= ImGui::ColorEdit4("Fond", &x.splashColor.x, ImGuiColorEditFlags_NoInputs);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120);
    changed |= ImGui::DragFloat("Durée (s)", &x.splashSeconds, 0.05f, 0.0f, 10.0f, "%.1f");

    if (android) {
        ImGui::SeparatorText("Android");
        changed |= ImGui::Checkbox("Textures compressées ETC2 (4x moins de mémoire GPU)", &x.compressTextures);
        if (x.compressTextures) changed |= ImGui::InputTextWithHint("Ne pas compresser", "fonts/**, *height*", &x.textureCompressionExclude);
        changed |= ImGui::InputTextWithHint("Identifiant", defaultPackageId(ps).c_str(), &x.packageId);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Identifiant unique de l'application (com.studio.jeu) ; vide = généré");
        changed |= ImGui::Checkbox("Vibration (permission VIBRATE)", &x.vibration);
        changed |= ImGui::Checkbox("Réseau / multijoueur (permission INTERNET)", &x.network);
        changed |= ImGui::Checkbox("Microphone (permission RECORD_AUDIO)", &x.microphone);
        changed |= ImGui::ColorEdit3("Fond de l'icône adaptative", &x.iconBackground.x, ImGuiColorEditFlags_NoInputs);
        int minSdk = static_cast<int>(x.minSdk), targetSdk = static_cast<int>(x.targetSdk);
        ImGui::SetNextItemWidth(120);
        if (ImGui::InputInt("API minimale", &minSdk)) x.minSdk = static_cast<u32>(std::clamp(minSdk, 26, 40)), changed = true;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120);
        if (ImGui::InputInt("API cible", &targetSdk)) x.targetSdk = static_cast<u32>(std::clamp(targetSdk, 26, 40)), changed = true;
        ImGui::TextUnformatted("Processeurs :");
        for (const char* abi : {"arm64-v8a", "armeabi-v7a", "x86_64"}) {
            ImGui::SameLine();
            bool on = std::find(x.abis.begin(), x.abis.end(), abi) != x.abis.end();
            if (ImGui::Checkbox(abi, &on)) {
                if (on) x.abis.push_back(abi);
                else std::erase(x.abis, std::string(abi));
                changed = true;
            }
        }
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("arm64-v8a : téléphones et tablettes ; armeabi-v7a : anciens téléphones 32 bits (entrée de gamme) ; x86_64 : émulateurs et Chromebooks");
    }
    if (release) {
        ImGui::SeparatorText("Signature");
        changed |= ImGui::InputText("Keystore", &x.keystorePath);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Fichier de clé (relatif au projet ou absolu). Gardez-en une copie : il est indispensable pour publier les mises à jour.");
        changed |= ImGui::InputText("Alias de la clé", &x.keyAlias);
        ImGui::InputText("Mot de passe du keystore", &m_storePassword, ImGuiInputTextFlags_Password);
        ImGui::InputText("Mot de passe de la clé", &m_keyPassword, ImGuiInputTextFlags_Password);
        ImGui::TextDisabled("Les mots de passe ne sont jamais enregistrés (vide = celui du keystore).");
        if (ImGui::TreeNode("Créer un keystore")) {
            ImGui::InputText("Alias", &m_newAlias);
            ImGui::InputText("Propriétaire (nom ou studio)", &m_newOwner);
            ImGui::InputText("Mot de passe (6 caractères minimum)", &m_newPassword, ImGuiInputTextFlags_Password);
            if (ImGui::Button("Créer keys/release.p12")) {
                const fs::path path = project.root() / "keys" / "release.p12";
                if (Status st = createKeystore(findAndroidToolchain(editorDirectory), path, m_newAlias, m_newPassword, m_newOwner); !st) {
                    s.notify(st.error().message);
                } else {
                    x.keystorePath = "keys/release.p12";
                    x.keyAlias = m_newAlias;
                    m_storePassword = m_newPassword;
                    m_newPassword.clear();
                    changed = true;
                    s.notify("Keystore créé : " + path.string() + " (sauvegardez-le en lieu sûr)");
                }
            }
            ImGui::TreePop();
        }
    }
    if (changed)
        if (Status st = project.save(); !st) s.notify("Réglages non enregistrés : " + st.error().message);

    ImGui::SeparatorText("Sortie");
    ImGui::InputTextWithHint("Dossier", (project.root() / "build" / kTargetDirs[m_target]).string().c_str(), &m_output);

    // Checks.
    std::vector<std::string> problems;
    if (m_target == kWebTarget && ps.mode != ProjectMode::Mode2D)
        problems.push_back("La cible Web demande un projet 2D.");
    if (android) {
        const AndroidToolchain tools = findAndroidToolchain(editorDirectory);
        problems = checkAndroidExport(project, tools);
        ImGui::TextDisabled("SDK : %s", tools.sdk.empty() ? "introuvable (ANDROID_HOME)" : tools.sdk.string().c_str());
        ImGui::TextDisabled("Gradle : %s", tools.gradle.empty() ? "introuvable (PATH ou AGR_GRADLE)" : tools.gradle.string().c_str());
        ImGui::TextDisabled("Modèles d'export : %s", tools.templates.empty() ? "introuvables" : tools.templates.string().c_str());
        if (release && x.keystorePath.empty()) problems.push_back("choisissez ou créez un keystore");
        if (release && m_storePassword.empty()) problems.push_back("saisissez le mot de passe du keystore");
    }
    if (m_target == kWindowsTarget) {
        const fs::path player = findWindowsPlayer(editorDirectory);
        ImGui::TextDisabled("Lecteur Windows : %s", player.empty() ? "introuvable" : player.string().c_str());
        if (player.empty()) problems.push_back("lecteur Windows introuvable : export_templates/windows-x64/agr_player.exe (preset CMake windows-x64)");
    }
    if (s.ctx.dirty()) problems.push_back("la scène a des modifications non enregistrées (le jeu exporte les fichiers enregistrés)");
    for (const std::string& p : problems) ImGui::TextColored(palette::toVec4(palette::kWarning), "%s", p.c_str());
    ImGui::EndDisabled();

    if (m_target == 1 || m_target == 2) {  // one-click deploy (APK)
        ImGui::BeginDisabled(running);
        ImGui::Checkbox("Installer et lancer sur l'appareil", &m_deploy);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Après l'export : adb install, puis démarrage du jeu (débogage USB ou Wi-Fi activé sur le téléphone, ou émulateur)");
        if (m_deploy) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(220);
            const std::string current = m_device.empty() ? std::string("(le seul connecté)") : m_device;
            if (ImGui::BeginCombo("##device", current.c_str())) {
                if (ImGui::Selectable("(le seul connecté)", m_device.empty())) m_device.clear();
                for (const AndroidDevice& d : m_devices) {
                    const std::string label = d.serial + (d.model.empty() ? "" : " - " + d.model) + (d.ready() ? "" : " (" + d.state + ")");
                    ImGui::BeginDisabled(!d.ready());
                    if (ImGui::Selectable(label.c_str(), m_device == d.serial)) m_device = d.serial;
                    ImGui::EndDisabled();
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            if (ImGui::Button("Actualiser")) {
                auto devices = listAndroidDevices(findAndroidToolchain(editorDirectory));
                m_devicesError = devices ? std::string() : devices.error().message;
                m_devices = devices ? devices.value() : std::vector<AndroidDevice>{};
                if (devices && m_devices.empty()) m_devicesError = "aucun appareil (débogage USB activé ? câble ? émulateur lancé ?)";
            }
            if (!m_devicesError.empty()) ImGui::TextColored(palette::toVec4(palette::kWarning), "%s", m_devicesError.c_str());
        }
        ImGui::EndDisabled();
    }
    ImGui::BeginDisabled(running || !problems.empty() || s.ctx.playState() != PlayState::Edit);
    if (ImGui::Button(running ? "Export en cours..." : m_deploy && (m_target == 1 || m_target == 2) ? "Exporter et lancer" : "Exporter", {160, 0}))
        start(s, editorDirectory);
    ImGui::EndDisabled();
    if (s.ctx.dirty()) {
        ImGui::SameLine();
        if (ImGui::Button("Enregistrer la scène")) {
            if (Status st = s.ctx.saveScene(); !st) s.notify(st.error().message);
        }
    }

    if (m_deviceLog.load() && ImGui::Button("Arrêter le journal de l'appareil")) stopDeviceLog();
    std::lock_guard lock(m_mutex);
    if (!m_result.empty()) {
        ImGui::TextColored(palette::toVec4(m_resultOk ? palette::kSuccess : palette::kError), "%s", m_result.c_str());
        if (m_resultOk && ImGui::SmallButton("Ouvrir le dossier")) {
            const fs::path p = m_resultPath;
            const std::string url = "file://" + (fs::is_directory(p) ? p : p.parent_path()).generic_string();
            if (!SDL_OpenURL(url.c_str())) s.notify(std::string("Impossible d'ouvrir : ") + SDL_GetError());
        }
    }
    ImGui::BeginChild("log", {0, 0}, ImGuiChildFlags_Borders);
    if (s.fonts.mono) ImGui::PushFont(s.fonts.mono, 0.0f);
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(m_log.size()));
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) ImGui::TextUnformatted(m_log[static_cast<usize>(i)].c_str());
    if (s.fonts.mono) ImGui::PopFont();
    if (running && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 20) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    ImGui::End();
}

} // namespace agr::editor
