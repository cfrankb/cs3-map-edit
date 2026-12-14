#include "layerdata.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include "logger.h"

#if defined(USE_QFILE)
#include "shared/qtgui/qfilewrap.h"
#else
#include "shared/FileWrap.h"
#endif

using jdoc = nlohmann::json;

layerdata_t g_layerdata[TOTAL_TILE_COUNT];

bool loadTileLayer(const std::string &filename, layerdata_t *layers, int baseIdx)
{
#if defined(USE_QFILE)
    QFileWrap file;
#else
    CFileWrap file;
#endif
    if (!file.open(filename, "rb"))
    {
        LOGE("can't open %s", filename.c_str());
        return false;
    }

    std::string json;
    auto size = file.getSize();
    char *t = new char[size + 1];
    if (!t)
    {
        LOGE("failed to allocate mem");
        return false;
    }
    file.read(t, size);
    file.close();
    t[size] = '\0';
    json = t;
    delete[] t;

    for (int i = 0; i < LAYER_TILE_COUNT; ++i)
    {
        layers[baseIdx + i].granular = 0;
        layers[baseIdx + i].nextTile = 0;
        layers[baseIdx + i].backTile = 0;
        layers[baseIdx + i].animeSpeed = 1;
        layers[baseIdx + i].tileType = LayerTileType::Background;
        layers[baseIdx + i].weight = 1;
        layers[baseIdx + i].flags = 0;
    }

    jdoc j;
    try
    {
        j = jdoc::parse(json);
    }
    catch (...)
    {
        LOGE("failed parse json");
        return false;
    }

    if (!j.contains("tiles") || !j["tiles"].is_array())
        return false;

    int i = 0;
    for (const auto &tile : j["tiles"])
    {
        if (!tile.contains("index"))
        {
            LOGW("no index in tileDef");
            continue;
        }

        int index = tile.at("index").get<int>();
        if (index < 0 || index >= TOTAL_TILE_COUNT)
        {
            LOGW("invalid index: %d for tileDef", index);
            continue;
        }

        // schema drift tripwire: the loader is the only consumer, so any
        // key it does not know means the editor moved ahead of the runtime
        static constexpr std::array<std::string_view, 10> KNOWN_KEYS = {
            "index", "next", "back", "speed", "type", "w", "granular",
            "flags", "manual", "tag"};
        for (const auto &[key, val] : tile.items())
            if (std::find(KNOWN_KEYS.begin(), KNOWN_KEYS.end(),
                          std::string_view(key)) == KNOWN_KEYS.end())
                LOGW("unknown key '%s' in tileDef %d", key.c_str(), index);

        layerdata_t &L = layers[baseIdx + index];
        L.nextTile = (uint16_t)tile.value("next", -1);
        if (L.nextTile == DUMMY_NEXT_TILE)
        {
            L.nextTile = 0;
        }
        else
        {
            L.nextTile += baseIdx;
        }
        L.backTile = (uint16_t)tile.value("back", -1);
        if (L.backTile == DUMMY_NEXT_TILE)
        {
            L.backTile = 0;
        }
        else
        {
            L.backTile += baseIdx;
        }
        L.animeSpeed = (uint8_t)tile.value("speed", 1);
        L.tileType = static_cast<LayerTileType>(tile.value("type", 0));
        L.weight = (uint8_t)tile.value("w", 1);
        L.granular = (uint8_t)tile.value("granular", 0);
        const bool manual = (bool)tile.value("manual", 0);
        L.flags = (uint8_t)tile.value("flags", 0);
        if (manual)
            L.flags |= TILE_FLAG_MANUAL;
        ++i;
    }
    LOGI("tile defs: %d", i);
    return true;
}

size_t validateTileGraph(const layerdata_t *layers)
{
    size_t issues = 0;
    for (int i = 0; i < TOTAL_TILE_COUNT; ++i)
    {
        const layerdata_t &L = layers[i];
        if (const int n = L.nextTile)
        {
            if (n >= TOTAL_TILE_COUNT)
            {
                LOGW("tile graph: 0x%x next 0x%x outside the table", i, n);
                ++issues;
            }
            else
            {
                const layerdata_t &N = layers[n];
                // mirror conflict: both edges exist but disagree, so the
                // reverse step can leave a chain it cannot return along
                if ((L.flags & TILE_FLAG_MANUAL) && N.backTile &&
                    N.backTile != i)
                {
                    LOGW("tile graph: 0x%x next 0x%x but 0x%x back 0x%x", i, n,
                         n, N.backTile);
                    ++issues;
                }
                // machine tile with no way home: ambient cyclers never step
                // backward, so only pads/flip-flops need the reverse edge
                if ((N.flags & (TILE_FLAG_PRESSURE_PAD | TILE_FLAG_FLIP_FLOP)) &&
                    !N.backTile)
                {
                    LOGW("tile graph: machine 0x%x has no backTile to retreat",
                         n);
                    ++issues;
                }
            }
        }
        if (const int b = L.backTile)
        {
            if (b >= TOTAL_TILE_COUNT)
            {
                LOGW("tile graph: 0x%x back 0x%x outside the table", i, b);
                ++issues;
            }
            else if ((L.flags & TILE_FLAG_MANUAL) && layers[b].nextTile &&
                     layers[b].nextTile != i)
            {
                LOGW("tile graph: 0x%x back 0x%x but 0x%x next 0x%x", i, b, b,
                     layers[b].nextTile);
                ++issues;
            }
        }
    }
    if (issues)
        LOGW("tile graph: %zu issue(s) found", issues);
    return issues;
}
