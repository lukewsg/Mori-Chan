#include "botHandler.hxx"

#include <dpp/appcommand.h>
#include <dpp/dispatcher.h>
#include <dpp/exception.h>
#include <dpp/guild.h>
#include <dpp/misc-enum.h>
#include <fstream>

[[nodiscard]] constexpr std::string toLower(std::string str) noexcept {
    for (char &c : str) {
        if (c >= 'A' && c <= 'Z') {
            c += 'a' - 'A';
        }
    }

    return str;
}

[[nodiscard]] std::string report::bot::getNickname(const dpp::snowflake guildId, const dpp::user author) noexcept {
    dpp::guild_member guildMem;

    try {
        guildMem = dpp::find_guild_member(guildId, author.id);
    }
    catch (dpp::cache_exception &e) {
        return author.global_name;
    }

    std::string nickname = guildMem.get_nickname();

    return nickname.empty() ? author.global_name : nickname;
}

[[nodiscard]] bool report::bot::shouldDelete(const std::string &message) noexcept {
    std::string lower = toLower(message);

    for (std::string &w : words)
        if (lower.contains(w))
            return true;
    
    return false;
}

void report::bot::handleMessage(const dpp::message_create_t &event) noexcept {
    if (!shouldDelete(event.msg.content) || !event.msg.attachments.empty())
        return;
    
    const std::string name = getNickname(event.msg.guild_id, event.msg.author);
    const std::vector<std::pair<dpp::user, dpp::guild_member>> &mentions = event.msg.mentions;
    const dpp::message_type type = event.msg.type;
    std::string *message = const_cast<std::string*>(&event.msg.content);
    std::string newMessage;
    
    if (type == dpp::mt_reply && !mentions.empty()) {
        newMessage = event.msg.content;
        
        newMessage.append(std::format(" {}", mentions.at(0).first.get_mention()));
        message = &newMessage;
    }

    const dpp::snowflake messageID = event.msg.id;
    const dpp::snowflake messageChannelID = event.msg.channel_id;
    const std::string content = *message;
    const std::string avatar = event.msg.author.get_avatar_url();

    withWebhook(messageChannelID, [messageID, messageChannelID, content, name, avatar](dpp::webhook wh) {
        wh.name = name;
        wh.avatar_url = avatar;

        // repost first, so the message isn't lost if the webhook no longer works
        bot->execute_webhook(wh, dpp::message(content), false, 0, "", [messageID, messageChannelID](const dpp::confirmation_callback_t &result) {
            if (result.is_error()) {
                bot->log(dpp::ll_error, std::format("Couldn't repost in channel {}: {}", static_cast<uint64_t>(messageChannelID), result.get_error().message));

                std::lock_guard lock{ webhooksMutex };
                webhooks.erase(messageChannelID);
                return;
            }

            bot->message_delete(messageID, messageChannelID);
        });
    });
}

void report::bot::withWebhook(const dpp::snowflake channelId, std::function<void(dpp::webhook)> action) noexcept {
    {
        std::unique_lock lock{ webhooksMutex };

        if (auto it = webhooks.find(channelId); it != webhooks.end()) {
            const dpp::webhook wh = it->second;
            lock.unlock();
            action(wh);
            return;
        }
    }

    auto remember = [channelId, action](const dpp::webhook &wh) {
        {
            std::lock_guard lock{ webhooksMutex };
            webhooks.insert_or_assign(channelId, wh);
        }

        action(wh);
    };

    // reuse a webhook the bot made earlier, otherwise create one
    bot->get_channel_webhooks(channelId, [channelId, remember](const dpp::confirmation_callback_t &result) {
        if (result.is_error()) {
            bot->log(dpp::ll_error, std::format("Couldn't list webhooks in channel {}: {}", static_cast<uint64_t>(channelId), result.get_error().message));
            return;
        }

        for (const auto &[id, wh] : result.get<dpp::webhook_map>()) {
            if (wh.user_obj.id == bot->me.id && !wh.token.empty()) {
                remember(wh);
                return;
            }
        }

        dpp::webhook newWebhook;
        newWebhook.channel_id = channelId;
        newWebhook.name = "Mori-Chan";

        bot->create_webhook(newWebhook, [channelId, remember](const dpp::confirmation_callback_t &created) {
            if (created.is_error()) {
                bot->log(dpp::ll_error, std::format("Couldn't create a webhook in channel {}: {}", static_cast<uint64_t>(channelId), created.get_error().message));
                return;
            }

            remember(created.get<dpp::webhook>());
        });
    });
}

void report::bot::loadWordConfig(const std::string &configPath) {
    std::fstream stream{ configPath.data(), stream.in };

    if (!stream.is_open())
        throw ConfigValueException("Couldn't load word config.");

    for (std::string line; std::getline(stream, line);) {
        if (line.empty() || line.at(0) == '#')
            continue;
        
        words.emplace_back(line);
    }
    
    bot->log(dpp::ll_info, std::format("Loaded word config ({} words).", words.size()));
}

void report::bot::loadTokenConfig(const std::string &configPath) {
    std::fstream stream{ configPath.data(), stream.in };

    if (!stream.is_open())
        throw ConfigValueException("Couldn't load token config.");

    for (std::string line; std::getline(stream, line);) {
        if (line.empty() || line.at(0) == '#')
            continue;
        
        botToken = line;
    }
}

void report::bot::handler() noexcept {
    try {
        loadTokenConfig("token.conf");
    }
    catch (ConfigValueException &e) {
        std::cout << e.what() << '\n';
        return;
    }
    
    bot = std::make_unique<dpp::cluster>(botToken.data(), dpp::i_default_intents | dpp::i_message_content);
    bot->on_log(dpp::utility::cout_logger());

    try {
        report::bot::loadWordConfig("words.conf");
    }
    catch (ConfigValueException &e) {
        bot->log(dpp::ll_critical, e.what());
        return;
    }
    
	bot->on_message_create([](const dpp::message_create_t &event) {
		if (!event.msg.author.is_bot()) {
			handleMessage(event);
		}
	});
  
    bot->on_ready([](const dpp::ready_t &event) {
        (void)event;
        
        bot->set_presence(dpp::presence(dpp::ps_dnd, dpp::at_custom, "I'm watching you."));
        });

    bot->start(dpp::st_wait);
}
