#pragma once

#include <dpp/dpp.h>
#include <dpp/snowflake.h>
#include <dpp/webhook.h>
#include <functional>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <exception>

class ConfigValueException : public std::exception {
private:
    std::string_view value;

public:
    ConfigValueException(std::string val) : value(val) {}

    const char *what() const noexcept override {
        return value.data();
    }
};

namespace report::bot {
	inline std::string botToken{};

    inline std::unique_ptr<dpp::cluster> bot{ nullptr };
    
    inline std::unordered_map<dpp::snowflake, dpp::webhook> webhooks;
    inline std::mutex webhooksMutex;
    inline std::vector<std::string> words;

    [[nodiscard]] std::string getNickname(const dpp::snowflake guildId, const dpp::user author) noexcept;
    [[nodiscard]] bool shouldDelete(const std::string &message) noexcept;
	void handleMessage(const dpp::message_create_t &event) noexcept;
    
    void withWebhook(const dpp::snowflake channelId, std::function<void(dpp::webhook)> action) noexcept;
    void loadWordConfig(const std::string &configPath);
    void loadTokenConfig(const std::string &configPath);
    
	void handler() noexcept;
};
