#ifndef GREENLIGHT_ENGINE_H
#define GREENLIGHT_ENGINE_H

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/string.hpp>
#include <cstdint>

namespace godot
{
    class GreenlightEngine : public RefCounted
    {
        GDCLASS(GreenlightEngine, RefCounted)

    protected:
        static void _bind_methods();

    public:
        GreenlightEngine() = default;
        ~GreenlightEngine() override = default;

        String get_engine_status() const;

        String get_engine_version() const;

        int64_t calculate_box_office(
            int64_t tickets,
            int64_t ticket_price
        ) const;
        String test_database(const String &database_path) const;
        String test_transactions(
            const String &database_path
) const;
    };
}

#endif