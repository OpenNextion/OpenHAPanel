#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "screen_config.h"
#include "screen_validate.h"
#include "unity.h"

static cJSON *parse_config_with_card(const char *card_json)
{
    const char *prefix =
        "{\"screens\":[{\"index\":0,\"title\":\"Energy\","
        "\"type\":\"sections\",\"badges\":[],\"cards\":[";
    const char *suffix = "]}]}";
    const size_t length = strlen(prefix) + strlen(card_json) + strlen(suffix) + 1;
    char *json = malloc(length);
    TEST_ASSERT_NOT_NULL(json);
    snprintf(json, length, "%s%s%s", prefix, card_json, suffix);
    cJSON *root = cJSON_Parse(json);
    free(json);
    TEST_ASSERT_NOT_NULL(root);
    return root;
}

static const screen_energy_sources_table_data_t *parse_energy_card(
    cJSON *json, screen_config_t *config)
{
    TEST_ASSERT_EQUAL(ESP_OK, screen_parse_config(json, config));
    TEST_ASSERT_EQUAL_UINT32(1, config->screen_count);
    TEST_ASSERT_EQUAL_UINT32(1, config->screens[0].card_count);
    TEST_ASSERT_EQUAL_INT(SCREEN_CARD_TYPE_ENERGY_SOURCES_TABLE,
                          config->screens[0].cards[0].type);
    return &config->screens[0].cards[0].data.energy_sources_table;
}

static const screen_energy_distribution_data_t *parse_energy_distribution_card(
    cJSON *json, screen_config_t *config)
{
    TEST_ASSERT_EQUAL(ESP_OK, screen_parse_config(json, config));
    TEST_ASSERT_EQUAL_UINT32(1, config->screen_count);
    TEST_ASSERT_EQUAL_UINT32(1, config->screens[0].card_count);
    TEST_ASSERT_EQUAL_INT(SCREEN_CARD_TYPE_ENERGY_DISTRIBUTION,
                          config->screens[0].cards[0].type);
    return &config->screens[0].cards[0].data.energy_distribution;
}

TEST_CASE("Statistics graph keeps typed options and extra fields on round trip", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"statistics-graph\",\"data\":{"
        "\"entities\":[\"sensor.a\",\"sensor.b\"],"
        "\"period\":\"5minute\",\"chart_type\":\"bar-stack\","
        "\"stat_types\":[\"mean\",\"min\",\"max\"],"
        "\"days_to_show\":0.25,\"hide_legend\":true,"
        "\"custom_option\":\"preserved\"}}"
    );
    screen_config_t config = {0};
    TEST_ASSERT_EQUAL(ESP_OK, screen_parse_config(json, &config));
    const screen_card_config_t *card = &config.screens[0].cards[0];
    TEST_ASSERT_EQUAL_INT(SCREEN_CARD_TYPE_STATISTICS_GRAPH, card->type);
    TEST_ASSERT_EQUAL_UINT32(2, card->data.statistics_graph.entity_count);
    TEST_ASSERT_EQUAL_STRING("sensor.b", card->data.statistics_graph.entities[1]);
    TEST_ASSERT_EQUAL_DOUBLE(0.25, card->data.statistics_graph.days_to_show);
    TEST_ASSERT_TRUE(card->data.statistics_graph.hide_legend);

    cJSON *serialized = screen_config_to_json(&config);
    TEST_ASSERT_NOT_NULL(serialized);
    TEST_ASSERT_EQUAL(ESP_OK, screen_validate_config(serialized));
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(
        cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(
            cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(serialized,
                "screens"), 0), "cards"), 0), "data");
    TEST_ASSERT_EQUAL_STRING("preserved",
        cJSON_GetObjectItemCaseSensitive(data, "custom_option")->valuestring);
    TEST_ASSERT_EQUAL_INT(3, cJSON_GetArraySize(
        cJSON_GetObjectItemCaseSensitive(data, "stat_types")));
    screen_free_config(&config);
    cJSON_Delete(serialized);
    cJSON_Delete(json);
}

TEST_CASE("Statistics graph and Energy Sources Table coexist", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"statistics-graph\",\"data\":{"
        "\"entities\":[\"sensor.a\"],\"stat_types\":\"mean\"}},"
        "{\"type\":\"energy-sources-table\",\"data\":{"
        "\"collection_key\":\"energy_dashboard\"}}"
    );
    screen_config_t config = {0};
    TEST_ASSERT_EQUAL(ESP_OK, screen_parse_config(json, &config));
    TEST_ASSERT_EQUAL_UINT32(2, config.screens[0].card_count);
    TEST_ASSERT_EQUAL_INT(SCREEN_CARD_TYPE_STATISTICS_GRAPH,
                          config.screens[0].cards[0].type);
    TEST_ASSERT_EQUAL_INT(SCREEN_CARD_TYPE_ENERGY_SOURCES_TABLE,
                          config.screens[0].cards[1].type);
    TEST_ASSERT_TRUE(config.screens[0].cards[0].data.statistics_graph.stat_types_single);
    cJSON *serialized = screen_config_to_json(&config);
    TEST_ASSERT_NOT_NULL(serialized);
    TEST_ASSERT_EQUAL(ESP_OK, screen_validate_config(serialized));
    screen_free_config(&config);
    cJSON_Delete(serialized);
    cJSON_Delete(json);
}

TEST_CASE("Energy Usage Graph configuration round trips", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"energy-usage-graph\",\"data\":{"
        "\"title\":\"Today\",\"collection_key\":\"energy_dashboard\","
        "\"combine_sources\":true,\"show_legend\":false,"
        "\"expand_legend\":true}}"
    );
    screen_config_t config = {0};
    TEST_ASSERT_EQUAL(ESP_OK, screen_parse_config(json, &config));
    const screen_card_config_t *card = &config.screens[0].cards[0];
    TEST_ASSERT_EQUAL_INT(SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH, card->type);
    TEST_ASSERT_EQUAL_STRING("Today", card->data.energy_usage_graph.title);
    TEST_ASSERT_TRUE(card->data.energy_usage_graph.combine_sources);
    TEST_ASSERT_FALSE(card->data.energy_usage_graph.show_legend);
    TEST_ASSERT_TRUE(card->data.energy_usage_graph.expand_legend);
    cJSON *serialized = screen_config_to_json(&config);
    TEST_ASSERT_NOT_NULL(serialized);
    TEST_ASSERT_EQUAL(ESP_OK, screen_validate_config(serialized));
    screen_free_config(&config);
    cJSON_Delete(serialized);
    cJSON_Delete(json);
}

TEST_CASE("Energy Sources Table config parses all supported fields", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"energy-sources-table\",\"data\":{"
        "\"title\":\"Utility usage\","
        "\"types\":[\"grid\",\"solar\",\"water\"],"
        "\"show_only_totals\":true,"
        "\"collection_key\":\"energy_dashboard\"}}"
    );
    TEST_ASSERT_EQUAL(ESP_OK, screen_validate_config(json));

    screen_config_t config = {0};
    const screen_energy_sources_table_data_t *card =
        parse_energy_card(json, &config);
    TEST_ASSERT_EQUAL_STRING("Utility usage", card->title);
    TEST_ASSERT_EQUAL_HEX32(SCREEN_ENERGY_TYPE_GRID |
                                SCREEN_ENERGY_TYPE_SOLAR |
                                SCREEN_ENERGY_TYPE_WATER,
                            card->types_mask);
    TEST_ASSERT_TRUE(card->show_only_totals);
    TEST_ASSERT_EQUAL_STRING("energy_dashboard", card->collection_key);

    screen_free_config(&config);
    TEST_ASSERT_EQUAL_UINT32(0, config.screen_count);
    TEST_ASSERT_NULL(config.screens);
    cJSON_Delete(json);
}

TEST_CASE("Energy Sources Table config applies omitted defaults", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"energy-sources-table\",\"data\":{}}"
    );
    screen_config_t config = {0};
    const screen_energy_sources_table_data_t *card =
        parse_energy_card(json, &config);

    TEST_ASSERT_NULL(card->title);
    TEST_ASSERT_EQUAL_HEX32(SCREEN_ENERGY_TYPE_ALL, card->types_mask);
    TEST_ASSERT_FALSE(card->show_only_totals);
    TEST_ASSERT_EQUAL_STRING(SCREEN_ENERGY_DEFAULT_COLLECTION_KEY,
                             card->collection_key);

    screen_free_config(&config);
    cJSON_Delete(json);
}

TEST_CASE("Energy Sources Table config round trips through canonical JSON", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"energy-sources-table\",\"data\":{"
        "\"types\":[\"battery\",\"home\"],"
        "\"collection_key\":\"energy_wall_panel\"}}"
    );
    screen_config_t parsed = {0};
    const screen_energy_sources_table_data_t *first =
        parse_energy_card(json, &parsed);
    TEST_ASSERT_EQUAL_HEX32(SCREEN_ENERGY_TYPE_BATTERY |
                                SCREEN_ENERGY_TYPE_HOME,
                            first->types_mask);

    cJSON *serialized = screen_config_to_json(&parsed);
    TEST_ASSERT_NOT_NULL(serialized);
    TEST_ASSERT_EQUAL(ESP_OK, screen_validate_config(serialized));

    const cJSON *card_json = cJSON_GetArrayItem(
        cJSON_GetObjectItemCaseSensitive(
            cJSON_GetArrayItem(
                cJSON_GetObjectItemCaseSensitive(serialized, "screens"), 0),
            "cards"),
        0);
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(card_json, "data");
    TEST_ASSERT_EQUAL_STRING("energy-sources-table",
                             cJSON_GetObjectItemCaseSensitive(card_json, "type")->valuestring);
    TEST_ASSERT_FALSE(cJSON_IsTrue(
        cJSON_GetObjectItemCaseSensitive(data, "show_only_totals")));
    TEST_ASSERT_EQUAL_STRING("energy_wall_panel",
                             cJSON_GetObjectItemCaseSensitive(data, "collection_key")->valuestring);
    TEST_ASSERT_EQUAL_INT(2, cJSON_GetArraySize(
        cJSON_GetObjectItemCaseSensitive(data, "types")));

    screen_config_t reparsed = {0};
    const screen_energy_sources_table_data_t *second =
        parse_energy_card(serialized, &reparsed);
    TEST_ASSERT_EQUAL_HEX32(first->types_mask, second->types_mask);
    TEST_ASSERT_EQUAL_STRING(first->collection_key, second->collection_key);

    screen_free_config(&reparsed);
    cJSON_Delete(serialized);
    screen_free_config(&parsed);
    cJSON_Delete(json);
}

TEST_CASE("Energy Sources Table config rejects invalid source types", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"energy-sources-table\",\"data\":{"
        "\"types\":[\"grid\",\"invalid\"]}}"
    );
    TEST_ASSERT_NOT_EQUAL(ESP_OK, screen_validate_config(json));
    cJSON_Delete(json);
}

TEST_CASE("Energy Sources Table config rejects a non-array types field", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"energy-sources-table\",\"data\":{"
        "\"types\":\"grid\"}}"
    );
    TEST_ASSERT_NOT_EQUAL(ESP_OK, screen_validate_config(json));
    cJSON_Delete(json);
}

TEST_CASE("Energy Sources Table config rejects invalid collection keys", "[screen]")
{
    const char *invalid_cards[] = {
        "{\"type\":\"energy-sources-table\",\"data\":{\"collection_key\":\"dashboard\"}}",
        "{\"type\":\"energy-sources-table\",\"data\":{\"collection_key\":\"energy_bad key\"}}",
        "{\"type\":\"energy-sources-table\",\"data\":{\"collection_key\":42}}",
    };

    for (size_t i = 0; i < sizeof(invalid_cards) / sizeof(invalid_cards[0]); i++) {
        cJSON *json = parse_config_with_card(invalid_cards[i]);
        TEST_ASSERT_NOT_EQUAL(ESP_OK, screen_validate_config(json));
        cJSON_Delete(json);
    }
}

TEST_CASE("Energy Distribution config parses all supported fields", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"energy-distribution\",\"data\":{"
        "\"title\":\"Energy flow\","
        "\"collection_key\":\"energy_dashboard\"}}"
    );
    TEST_ASSERT_EQUAL(ESP_OK, screen_validate_config(json));

    screen_config_t config = {0};
    const screen_energy_distribution_data_t *card =
        parse_energy_distribution_card(json, &config);
    TEST_ASSERT_EQUAL_STRING("Energy flow", card->title);
    TEST_ASSERT_EQUAL_STRING("energy_dashboard", card->collection_key);

    screen_free_config(&config);
    TEST_ASSERT_EQUAL_UINT32(0, config.screen_count);
    TEST_ASSERT_NULL(config.screens);
    cJSON_Delete(json);
}

TEST_CASE("Energy Distribution config defaults collection key to empty", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"energy-distribution\",\"data\":{}}"
    );
    screen_config_t config = {0};
    const screen_energy_distribution_data_t *card =
        parse_energy_distribution_card(json, &config);

    TEST_ASSERT_NULL(card->title);
    TEST_ASSERT_EQUAL_STRING("", card->collection_key);

    cJSON *serialized = screen_config_to_json(&config);
    TEST_ASSERT_NOT_NULL(serialized);
    TEST_ASSERT_EQUAL(ESP_OK, screen_validate_config(serialized));
    const cJSON *card_json = cJSON_GetArrayItem(
        cJSON_GetObjectItemCaseSensitive(
            cJSON_GetArrayItem(
                cJSON_GetObjectItemCaseSensitive(serialized, "screens"), 0),
            "cards"),
        0);
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(card_json, "data");
    TEST_ASSERT_EQUAL_STRING(
        "", cJSON_GetObjectItemCaseSensitive(data, "collection_key")->valuestring);

    screen_free_config(&config);
    cJSON_Delete(serialized);
    cJSON_Delete(json);
}

TEST_CASE("Energy Distribution config accepts null defaults", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"energy-distribution\",\"data\":{"
        "\"title\":null,\"collection_key\":null}}"
    );
    screen_config_t config = {0};
    const screen_energy_distribution_data_t *card =
        parse_energy_distribution_card(json, &config);

    TEST_ASSERT_NULL(card->title);
    TEST_ASSERT_EQUAL_STRING("", card->collection_key);

    screen_free_config(&config);
    cJSON_Delete(json);
}

TEST_CASE("Energy Distribution config round trips through canonical JSON", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"energy-distribution\",\"data\":{"
        "\"title\":\"House energy\","
        "\"collection_key\":\"energy_wall_panel\"}}"
    );
    screen_config_t parsed = {0};
    const screen_energy_distribution_data_t *first =
        parse_energy_distribution_card(json, &parsed);

    cJSON *serialized = screen_config_to_json(&parsed);
    TEST_ASSERT_NOT_NULL(serialized);
    TEST_ASSERT_EQUAL(ESP_OK, screen_validate_config(serialized));

    const cJSON *card_json = cJSON_GetArrayItem(
        cJSON_GetObjectItemCaseSensitive(
            cJSON_GetArrayItem(
                cJSON_GetObjectItemCaseSensitive(serialized, "screens"), 0),
            "cards"),
        0);
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(card_json, "data");
    TEST_ASSERT_EQUAL_STRING(
        "energy-distribution",
        cJSON_GetObjectItemCaseSensitive(card_json, "type")->valuestring);
    TEST_ASSERT_EQUAL_STRING(
        "House energy",
        cJSON_GetObjectItemCaseSensitive(data, "title")->valuestring);
    TEST_ASSERT_EQUAL_STRING(
        "energy_wall_panel",
        cJSON_GetObjectItemCaseSensitive(data, "collection_key")->valuestring);

    screen_config_t reparsed = {0};
    const screen_energy_distribution_data_t *second =
        parse_energy_distribution_card(serialized, &reparsed);
    TEST_ASSERT_EQUAL_STRING(first->title, second->title);
    TEST_ASSERT_EQUAL_STRING(first->collection_key, second->collection_key);

    screen_free_config(&reparsed);
    cJSON_Delete(serialized);
    screen_free_config(&parsed);
    cJSON_Delete(json);
}

TEST_CASE("Energy Distribution config rejects invalid fields", "[screen]")
{
    const char *invalid_cards[] = {
        "{\"type\":\"energy-distribution\",\"data\":{\"title\":42}}",
        "{\"type\":\"energy-distribution\",\"data\":{\"collection_key\":\"dashboard\"}}",
        "{\"type\":\"energy-distribution\",\"data\":{\"collection_key\":\"energy_bad key\"}}",
        "{\"type\":\"energy-distribution\",\"data\":{\"collection_key\":42}}",
    };

    for (size_t i = 0; i < sizeof(invalid_cards) / sizeof(invalid_cards[0]); i++) {
        cJSON *json = parse_config_with_card(invalid_cards[i]);
        TEST_ASSERT_NOT_EQUAL(ESP_OK, screen_validate_config(json));
        cJSON_Delete(json);
    }
}

TEST_CASE("Screen config rejects unknown card types", "[screen]")
{
    cJSON *json = parse_config_with_card(
        "{\"type\":\"unknown-card\",\"data\":{}}"
    );
    TEST_ASSERT_NOT_EQUAL(ESP_OK, screen_validate_config(json));
    cJSON_Delete(json);
}
