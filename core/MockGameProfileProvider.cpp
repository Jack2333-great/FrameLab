#include "MockGameProfileProvider.h"

GameProfile MockGameProfileProvider::getProfile(const QString& gameName) const
{
    GameProfile profile;

    if (gameName.compare("Cyberpunk 2077", Qt::CaseInsensitive) == 0) {
        profile.gameName = "Cyberpunk 2077";

        profile.graphicsPresets = {
            "Low",
            "Medium",
            "High",
            "Ultra"
        };

        profile.supportsRayTracing = true;

        profile.rayTracingPresets = {
            "RT Low",
            "RT Medium",
            "RT Ultra",
            "RT Overdrive"
        };

        profile.upscalingMethods = {
            "DLSS",
            "FSR",
            "XeSS"
        };

        profile.upscalingQualityModes = {
            "Quality",
            "Balanced",
            "Performance",
            "Ultra Performance"
        };

        profile.source = "Mock";

        return profile;
    }

    if (gameName.compare("War Thunder", Qt::CaseInsensitive) == 0) {
        profile.gameName = "War Thunder";

        profile.graphicsPresets = {
            "Minimum",
            "Low",
            "Medium",
            "High",
            "Movie"
        };

        profile.supportsRayTracing = false;

        profile.rayTracingPresets = {};

        profile.upscalingMethods = {
            "FSR"
        };

        profile.upscalingQualityModes = {
            "Quality",
            "Balanced",
            "Performance"
        };

        profile.source = "Mock";

        return profile;
    }

    profile.gameName = gameName;
    profile.graphicsPresets = {
        "Low",
        "Medium",
        "High",
        "Ultra"
    };

    profile.supportsRayTracing = false;
    profile.source = "Mock Default";

    return profile;
}
