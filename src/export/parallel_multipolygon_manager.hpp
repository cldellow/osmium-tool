#ifndef EXPORT_PARALLEL_MULTIPOLYGON_MANAGER_HPP
#define EXPORT_PARALLEL_MULTIPOLYGON_MANAGER_HPP

/*

Osmium -- OpenStreetMap data manipulation command line tool
https://osmcode.org/osmium-tool/

Copyright (C) 2013-2026  Jochen Topf <jochen@topf.org>

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.

*/

#include "export_handler.hpp"

#include <cassert>
#include <osmium/area/stats.hpp>
#include <osmium/memory/buffer.hpp>
#include <osmium/osm/location.hpp>
#include <osmium/osm/relation.hpp>
#include <osmium/osm/tag.hpp>
#include <osmium/osm/way.hpp>
#include <osmium/relations/relations_manager.hpp>
#include <osmium/tags/taglist.hpp>
#include <osmium/tags/tags_filter.hpp>
#include <osmium/thread/pool.hpp>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <deque>
#include <future>
#include <utility>
#include <vector>

/**
 * Like osmium::area::MultipolygonManager, but areas are assembled in the
 * thread pool instead of on the thread reading the input, which spends most
 * of an export of boundaries or other large areas assembling them.
 *
 * When a relation is complete (or a closed way could be an area), it and
 * its member ways are copied into a buffer and handed to the pool. Results
 * are taken back strictly in the order they were handed over, once more
 * than max_pending are waiting, so the output order depends only on the
 * input (not on timing): areas come out a little later relative to the
 * nodes and ways around them than with MultipolygonManager, but the same
 * input always gives the same output.
 *
 * With write_areas_to(), the pool also turns each area into its feature's
 * text, and the features are written as their results are taken back.
 *
 * Call drain() after the second pass, before the final flush_output(), to
 * take back the remaining results.
 */
template <typename TAssembler>
class ParallelMultipolygonManager : public osmium::relations::RelationsManager<ParallelMultipolygonManager<TAssembler>, false, true, false> {

    using assembler_config_type = typename TAssembler::config_type;

    struct result {
        osmium::memory::Buffer buffer;
        osmium::area::area_stats stats;
        std::vector<PreparedArea> prepared;
    };

    // Assembles the area of the relation (first item) from its member ways
    // (the other items), or of the closed way (the only item).
    class assemble_task {

        osmium::memory::Buffer m_input;
        const assembler_config_type* m_config;
        const ExportHandler* m_writer;

    public:

        assemble_task(osmium::memory::Buffer&& input, const assembler_config_type& config, const ExportHandler* writer) :
            m_input(std::move(input)),
            m_config(&config),
            m_writer(writer) {
        }

        result operator()() {
            result r{osmium::memory::Buffer{1024, osmium::memory::Buffer::auto_grow::yes}, {}, {}};
            auto it = m_input.begin();
            try {
                TAssembler assembler{*m_config};
                if (it->type() == osmium::item_type::relation) {
                    const auto& relation = static_cast<const osmium::Relation&>(*it);
                    std::vector<const osmium::Way*> ways;
                    for (++it; it != m_input.end(); ++it) {
                        ways.push_back(static_cast<const osmium::Way*>(&*it));
                    }
                    assembler(relation, ways, r.buffer);
                } else {
                    assembler(static_cast<const osmium::Way&>(*it), r.buffer);
                }
                r.stats = assembler.stats();
            } catch (const osmium::invalid_location&) {
                // ignored, as in MultipolygonManager
            }
            if (m_writer != nullptr) {
                m_writer->prepare_areas(r.buffer, r.prepared);
                r.buffer = osmium::memory::Buffer{};
            }
            return r;
        }

    }; // class assemble_task

    assembler_config_type m_assembler_config;
    osmium::area::area_stats m_stats;
    osmium::TagsFilter m_filter;
    osmium::thread::Pool& m_pool;
    std::size_t m_max_pending;
    std::deque<std::future<result>> m_pending;
    ExportHandler* m_writer = nullptr;

    void take_oldest() {
        result r = m_pending.front().get();
        m_pending.pop_front();
        if (m_writer != nullptr) {
            m_writer->write_prepared_areas(r.prepared);
        } else {
            this->buffer().add_buffer(r.buffer);
            this->buffer().commit();
        }
        m_stats += r.stats;
    }

    void submit(osmium::memory::Buffer&& input) {
        m_pending.push_back(m_pool.submit(assemble_task{std::move(input), m_assembler_config, m_writer}));
        while (m_pending.size() > m_max_pending) {
            take_oldest();
        }
    }

    static osmium::memory::Buffer new_input() {
        return osmium::memory::Buffer{4096, osmium::memory::Buffer::auto_grow::yes};
    }

public:

    explicit ParallelMultipolygonManager(assembler_config_type assembler_config,
                                         osmium::TagsFilter filter = osmium::TagsFilter{true},
                                         osmium::thread::Pool& pool = osmium::thread::Pool::default_instance(),
                                         std::size_t max_pending = 1000) :
        m_assembler_config(std::move(assembler_config)),
        m_filter(std::move(filter)),
        m_pool(pool),
        m_max_pending(max_pending) {
    }

    ParallelMultipolygonManager(const ParallelMultipolygonManager&) = delete;
    ParallelMultipolygonManager& operator=(const ParallelMultipolygonManager&) = delete;
    ParallelMultipolygonManager(ParallelMultipolygonManager&&) = delete;
    ParallelMultipolygonManager& operator=(ParallelMultipolygonManager&&) = delete;

    ~ParallelMultipolygonManager() noexcept {
        try {
            for (auto& f : m_pending) {
                f.wait();
            }
        } catch (...) { // NOLINT(bugprone-empty-catch)
        }
    }

    const osmium::area::area_stats& stats() const noexcept {
        return m_stats;
    }

    /**
     * Have the pool also turn the areas into features of the handler's
     * output format, if it supports that, and write them to the handler
     * directly as they are taken back instead of adding them to the output
     * buffer. Call before the second pass.
     */
    void write_areas_to(ExportHandler& handler) noexcept {
        m_writer = handler.prepares_areas() ? &handler : nullptr;
    }

    /// Take back all results still being assembled, in order.
    void drain() {
        while (!m_pending.empty()) {
            take_oldest();
        }
    }

    // As in MultipolygonManager: relations tagged type=multipolygon or
    // type=boundary with at least one way member.
    bool new_relation(const osmium::Relation& relation) const {
        const char* type = relation.tags().get_value_by_key("type");
        if (type == nullptr) {
            return false;
        }
        if (((!std::strcmp(type, "multipolygon")) || (!std::strcmp(type, "boundary"))) && osmium::tags::match_any_of(relation.tags(), m_filter)) {
            return std::any_of(relation.members().cbegin(), relation.members().cend(), [](const osmium::RelationMember& member) {
                return member.type() == osmium::item_type::way;
            });
        }
        return false;
    }

    void complete_relation(const osmium::Relation& relation) {
        auto input = new_input();
        input.add_item(relation);
        input.commit();
        for (const auto& member : relation.members()) {
            if (member.ref() != 0) {
                const osmium::Way* way = this->get_member_way(member.ref());
                assert(way != nullptr);
                input.add_item(*way);
                input.commit();
            }
        }
        submit(std::move(input));
    }

    // As in MultipolygonManager::after_way(), with the assembling in the pool.
    void after_way(const osmium::Way& way) {
        // you need at least 4 nodes to make up a polygon
        if (way.nodes().size() <= 3) {
            return;
        }
        if (way.nodes().front().location().is_undefined() || way.nodes().back().location().is_undefined()) {
            return;
        }
        if (!way.ends_have_same_location()) {
            return;
        }
        if (way.tags().has_tag("area", "no") || osmium::tags::match_none_of(way.tags(), m_filter)) {
            return;
        }
        auto input = new_input();
        input.add_item(way);
        input.commit();
        submit(std::move(input));
    }

}; // class ParallelMultipolygonManager

#endif // EXPORT_PARALLEL_MULTIPOLYGON_MANAGER_HPP
