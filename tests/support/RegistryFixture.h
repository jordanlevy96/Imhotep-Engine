/** @file RegistryFixture.h Gives each test case the Registry singleton and empties it afterwards. */
#pragma once

#include "controllers/Registry.h"

struct RegistryFixture
{
    Registry &registry = Registry::GetInstance();
    ~RegistryFixture() { registry.Shutdown(); }
};
