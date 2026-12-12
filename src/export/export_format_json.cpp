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

#include "export_format_json.hpp"
#include "json_string.hpp"

#include "../exception.hpp"
#include "../util.hpp"

#include <osmium/geom/coordinates.hpp>
#include <osmium/io/detail/read_write.hpp>
#include <osmium/osm.hpp>

#include <array>
#include <iterator>
#include <cstdio>
#include <string>

static constexpr const std::size_t initial_buffer_size = 1024UL * 1024UL;
static constexpr const std::size_t flush_buffer_size   =  800UL * 1024UL;

ExportFormatJSON::ExportFormatJSON(const std::string& output_format,
                                   const std::string& output_filename,
                                   osmium::io::overwrite overwrite,
                                   osmium::io::fsync fsync,
                                   const options_type& options) :
    ExportFormat(options),
    m_fd(osmium::io::detail::open_for_writing(output_filename, overwrite)),
    m_fsync(fsync),
    m_text_sequence_format(output_format == "geojsonseq"),
    m_with_record_separator(m_text_sequence_format && options.format_options.is_true("print_record_separator")) {
    m_buffer.reserve(initial_buffer_size);
    if (!m_text_sequence_format) {
        m_buffer += R"({"type":"FeatureCollection","features":[)";
        m_buffer += '\n';
    }
    m_committed_size = m_buffer.size();

    if (output_format == "geojsonseq") {
        const auto prs = options.format_options.get("print_record_separator");
        if (prs != "true" && prs != "false") {
            throw config_error{"Unknown value for print_record_separator option: '" + prs + "'."};
        }
    }
}

void ExportFormatJSON::flush_to_output() {
    osmium::io::detail::reliable_write(m_fd, m_buffer.data(), m_buffer.size());
    m_buffer.clear();
    m_committed_size = 0;
}

void ExportFormatJSON::start_feature(const std::string& prefix, osmium::object_id_type id) {
    rollback_uncomitted();

    if (m_count > 0) {
        if (!m_text_sequence_format) {
            m_buffer += ',';
        }
        m_buffer += '\n';
    }

    if (m_with_record_separator) {
        m_buffer += static_cast<char>(0x1e);
    }

    m_buffer += R"({"type":"Feature")";

    if (options().unique_id == unique_id_type::counter) {
        m_buffer += R"(,"id":)";
        m_buffer += std::to_string(m_count + 1);
    } else if (options().unique_id == unique_id_type::type_id) {
        m_buffer += R"(,"id":")";
        m_buffer += prefix;
        m_buffer += std::to_string(id);
        m_buffer += '"';
    }
}

void ExportFormatJSON::add_option(std::string& buf, const std::string& name) {
    append_json_string(buf, name);
    buf += ':';
}

void ExportFormatJSON::add_attributes(std::string& buf, const osmium::OSMObject& object) const {

    if (!options().type.empty()) {
        add_option(buf, options().type);
        buf += '"';
        buf += object_type_as_string(object);
        buf += '"';
        buf += ',';
    }

    if (!options().id.empty()) {
        add_option(buf, options().id);
        buf += std::to_string(object.type() == osmium::item_type::area ? osmium::area_id_to_object_id(object.id()) : object.id());
        buf += ',';
    }

    if (!options().version.empty()) {
        add_option(buf, options().version);
        buf += std::to_string(object.version());
        buf += ',';
    }

    if (!options().changeset.empty()) {
        add_option(buf, options().changeset);
        buf += std::to_string(object.changeset());
        buf += ',';
    }

    if (!options().uid.empty()) {
        add_option(buf, options().uid);
        buf += std::to_string(object.uid());
        buf += ',';
    }

    if (!options().user.empty()) {
        add_option(buf, options().user);
        append_json_string(buf, object.user());
        buf += ',';
    }

    if (!options().timestamp.empty()) {
        add_option(buf, options().timestamp);
        buf += std::to_string(object.timestamp().seconds_since_epoch());
        buf += ',';
    }

    if (!options().way_nodes.empty() && object.type() == osmium::item_type::way) {
        add_option(buf, options().way_nodes);
        buf += '[';
        for (const auto& nr : static_cast<const osmium::Way&>(object).nodes()) {
            buf += std::to_string(nr.ref());
            buf += ',';
        }

        if (buf.back() == ',') {
            buf.back() = ']';
        } else {
            buf += ']';
        }
        buf += ',';
    }
}

bool ExportFormatJSON::add_properties(std::string& buf, const osmium::OSMObject& object) const {
    buf += R"(,"properties":{)";

    add_attributes(buf, object);

    const bool has_tags = add_tags(object, [&](const osmium::Tag& tag) {
        append_json_string(buf, tag.key());
        buf += ':';
        append_json_string(buf, tag.value());
        buf += ',';
    });

    if (!has_tags && !options().keep_untagged) {
        return false;
    }

    if (buf.back() == ',') {
        buf.back() = '}'; // end properties
    } else {
        buf += '}'; // end properties
    }
    buf += '}'; // end feature
    return true;
}

void ExportFormatJSON::commit_feature() {
    m_committed_size = m_buffer.size();
    ++m_count;

    if (m_buffer.size() > flush_buffer_size) {
        flush_to_output();
    }
}

void ExportFormatJSON::finish_feature(const osmium::OSMObject& object) {
    if (add_properties(m_buffer, object)) {
        commit_feature();
    }
}

namespace {

// Coordinates are stored as integers (degrees times 10^7), so write their
// digits directly instead of going through a double and printf, which took
// most of the time of a large export. Same text as "%.7f" with trailing
// zeros removed: "10.0", "-1.5", "12.3456789".
void append_coordinate(std::string* buffer, int32_t coord) {
    osmium::detail::append_location_coordinate_to_string(std::back_inserter(*buffer), coord);
    if (coord % osmium::detail::coordinate_precision == 0) {
        *buffer += ".0";
    }
}

} // anonymous namespace

void ExportFormatJSON::create_coordinate(std::string& buf, const osmium::Location& location) {
    if (!location.valid()) {
        throw osmium::invalid_location{"invalid location"};
    }
    buf += '[';
    append_coordinate(&buf, location.x());
    buf += ',';
    append_coordinate(&buf, location.y());
    buf += ']';
}

void ExportFormatJSON::create_coordinate_list(std::string& buf, const osmium::NodeRefList& nrl) {
    buf += '[';
    for (auto const &nr : nrl) {
        create_coordinate(buf, nr.location());
        buf += ',';
    }

    if (buf.back() == ',') {
        buf.back() = ']';
    } else {
        buf += ']';
    }
}

void ExportFormatJSON::create_point(std::string& buf, const osmium::Node& node) {
    buf += R"(,"geometry":{"type":"Point","coordinates":)";
    create_coordinate(buf, node.location());
    buf += '}';
}

void ExportFormatJSON::create_linestring(std::string& buf, const osmium::Way& way) {
    buf += R"(,"geometry":{"type":"LineString","coordinates":)";
    create_coordinate_list(buf, way.nodes());
    buf += '}';
}

void ExportFormatJSON::create_multipolygon(std::string& buf, const osmium::Area& area) {
    buf += R"(,"geometry":{"type":"MultiPolygon","coordinates":)";
    buf += '[';
    for (const auto &outer_ring : area.outer_rings()) {
        buf += '[';
        create_coordinate_list(buf, outer_ring);
        for (const auto &inner_ring : area.inner_rings(outer_ring)) {
            buf += ",";
            create_coordinate_list(buf, inner_ring);
        }
        buf += "],";
    }
    buf.pop_back(); // remove trailing comma
    buf += "]}";
}

void ExportFormatJSON::node(const osmium::Node& node) {
    start_feature("n", node.id());
    create_point(m_buffer, node);
    finish_feature(node);
}

void ExportFormatJSON::way(const osmium::Way& way) {
    start_feature("w", way.id());
    create_linestring(m_buffer, way);
    finish_feature(way);
}

void ExportFormatJSON::area(const osmium::Area& area) {
    start_feature("a", area.id());
    create_multipolygon(m_buffer, area);
    finish_feature(area);
}

bool ExportFormatJSON::prepare_area(const osmium::Area& area, std::string& out) const {
    create_multipolygon(out, area);
    return add_properties(out, area);
}

void ExportFormatJSON::write_prepared_area(osmium::object_id_type id, const std::string& text) {
    start_feature("a", id);
    m_buffer += text;
    commit_feature();
}

void ExportFormatJSON::rollback_uncomitted() {
    m_buffer.resize(m_committed_size);
}

void ExportFormatJSON::close() {
    if (m_fd > 0) {
        rollback_uncomitted();

        m_buffer += '\n';
        if (!m_text_sequence_format) {
            m_buffer += "]}\n";
        }

        flush_to_output();
        if (m_fsync == osmium::io::fsync::yes) {
            osmium::io::detail::reliable_fsync(m_fd);
        }
        ::close(m_fd);
        m_fd = -1;
    }
}

