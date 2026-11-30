#pragma once

#include "GameProfile.h"

class MockGameProfileProvider
{
public:
    MockGameProfileProvider() = default;

    GameProfile getProfile(const QString& gameName) const;
};
