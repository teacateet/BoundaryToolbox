#include "Server/RoundManager.h"
#include "Logging/LogManager.h"
#include "Config/Config.h"
#include <cstdlib>

ServerConfig Config{};
std::string RegistrationToken, g_ServerId, g_ServerToken;
int GetCurrentPlayerCount() { std::abort(); }
bool IsServerHeartbeatHealthy() { std::abort(); }
SDK::UWorld* SDK::UWorld::GetWorld() { std::abort(); }
uintptr_t SDK::InSDKUtils::GetImageBase() { std::abort(); }
void ServerLog(const std::string&) { std::abort(); }
