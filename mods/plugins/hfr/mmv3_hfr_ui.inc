/* Included by the mod provider. Only the selected, offline package may
 * configure this feature. Never edit the persisted selection for a match. */
static bool hfr_selected(const ModPackageManager& manager) {
    return manager.feature_enabled(MMV3_HFR_PACKAGE, MMV3_HFR_FEATURE) ||
           manager.feature_implicitly_enabled(MMV3_HFR_PACKAGE, MMV3_HFR_FEATURE);
}

static bool hfr_exclude_from_match(ModPackageManager& manager, std::string* error) {
    if (!hfr_selected(manager)) return true;
    if (manager.set_feature_enabled(MMV3_HFR_PACKAGE, MMV3_HFR_FEATURE, false, error)
        && !hfr_selected(manager)) return true;
    if (error) *error = "High Frame Rate could not be disabled for netplay.";
    return false;
}

static std::string hfr_value(const char* option) {
    return state().manager.feature_option_value(MMV3_HFR_PACKAGE, MMV3_HFR_FEATURE, option);
}

static std::string hfr_description() {
    const std::string mode = hfr_value("mode");
    std::string text = "Offline only. Automatically disabled during netplay.\n\n";
    if (!hfr_selected(state().manager))
        return text + "Original frame rates and controls. Choices are kept for your next offline game.";
    if (mode == "restaurant")
        return text + "Removes the 25 FPS cap on the four restaurant tracks. Multiplayer still runs at 25 FPS with five or more active vehicles.";
    text += "Races and controls run at full PAL speed (~49.75 Hz) for up to eight players.";
    if (mode == "all") return text + " No extra frames are generated.";
    const std::string scope = hfr_value("scope");
    const std::string fps = hfr_value("fps") + " FPS";
    text += "\nRaces: " + (scope == "menus" ? "50 FPS" : fps);
    text += "  /  Menus: " + (scope == "races" ? "Original" : fps);
    return text + "\nNominal OpenGL targets: 60/75 Hz: 100 FPS, 120/144 Hz: 150 FPS, 165/180 Hz: 200 FPS, 240 Hz: 250 FPS.";
}
