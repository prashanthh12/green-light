#include "greenlight_engine.h"

#include <godot_cpp/core/class_db.hpp>
#include <limits>

using namespace godot;

void GreenlightEngine::_bind_methods()
{
    ClassDB::bind_method(
        D_METHOD("get_engine_status"),
        &GreenlightEngine::get_engine_status
    );

    ClassDB::bind_method(
        D_METHOD("get_engine_version"),
        &GreenlightEngine::get_engine_version
    );

    ClassDB::bind_method(
        D_METHOD(
            "calculate_box_office",
            "tickets",
            "ticket_price"
        ),
        &GreenlightEngine::calculate_box_office
    );
}

String GreenlightEngine::get_engine_status() const
{
    return "Greenlight Native Engine Connected";
}

String GreenlightEngine::get_engine_version() const
{
    return "0.1.0";
}

int64_t GreenlightEngine::calculate_box_office(
    int64_t tickets,
    int64_t ticket_price
) const
{
    if (tickets < 0 || ticket_price < 0)
    {
        return -1;
    }

    if (ticket_price != 0 &&
        tickets > std::numeric_limits<int64_t>::max()
                  / ticket_price)
    {
        return -1;
    }

    return tickets * ticket_price;
}