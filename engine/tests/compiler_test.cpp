#include <iostream>
#include <concepts>

template <std::integral T>
T calculate_revenue(T tickets, T ticket_price)
{
    return tickets * ticket_price;
}

int main()
{
    std::cout << "The Greenlight Engine\n";
    std::cout << "C++20 compiler working successfully.\n";

    int tickets = 1000;
    int ticket_price = 250;

    std::cout << "Test box office revenue: INR "
              << calculate_revenue(tickets, ticket_price)
              << '\n';

    return 0;
}