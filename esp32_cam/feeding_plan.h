#pragma once

#include <cstdio>
#include <cstring>
#include <ctime>

struct FeedingPlan {
    time_t mix_at;
    time_t feed_at;
    unsigned recipe_grams;
    unsigned grams_per_ingredient;
};

inline const char *make_feeding_plan(const char *request, time_t now, FeedingPlan &plan) {
    int year, month, day, hour, minute, grams;
    char extra;
    if (std::sscanf(request, "%4d-%2d-%2d %2d:%2d %4d %c",
                    &year, &month, &day, &hour, &minute, &grams, &extra) != 6 ||
        year < 2024 || month < 1 || month > 12 || day < 1 || day > 31 ||
        hour < 0 || hour > 23 || minute < 0 || minute > 59 ||
        grams < 1 || grams > 1000 || std::strlen(request) < 18 || request[16] != ' ') {
        return "Enter YYYY-MM-DD HH:MM grams (1-1000).";
    }

    // Round-trip both DST interpretations to catch skipped and repeated hours.
    time_t mix_at = 0;
    for (int daylight = 0; daylight <= 1; ++daylight) {
        std::tm local = {};
        local.tm_year = year - 1900;
        local.tm_mon = month - 1;
        local.tm_mday = day;
        local.tm_hour = hour;
        local.tm_min = minute;
        local.tm_isdst = daylight;
        const time_t candidate = std::mktime(&local);
        char date[17];
        if (candidate == -1 ||
            std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M", &local) != 16 ||
            std::strncmp(date, request, 16) != 0) {
            continue;
        }
        if (mix_at != 0 && candidate != mix_at) {
            return "That time occurs twice. Choose a time outside the clock change.";
        }
        mix_at = candidate;
    }
    if (mix_at == 0) {
        return "That local date or time does not exist. Check it and try again.";
    }

    constexpr time_t estimated_peak_seconds = 5 * 60 * 60;
    constexpr time_t clock_sync_floor = 1704067200;  // 2024-01-01 UTC
    if (now < clock_sync_floor) {
        return "Clock is syncing. Try again in a moment.";
    }
    if (mix_at <= now) {
        return "Choose a future dough-mixing time.";
    }
    const time_t feed_at = mix_at - estimated_peak_seconds;
    if (feed_at < now) {
        return "Allow at least 5 hours before mixing. Choose a later time.";
    }

    constexpr unsigned reserve_grams = 15;
    constexpr unsigned equal_parts = 3;
    const unsigned recipe_grams = static_cast<unsigned>(grams);
    plan = {mix_at, feed_at, recipe_grams,
            (recipe_grams + reserve_grams + equal_parts - 1) / equal_parts};
    return nullptr;
}
