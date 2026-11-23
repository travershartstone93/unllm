#include "miner_aggregate_groups.hpp"
#include "miner_select_group_row.hpp"
#include <iostream>
#include <string>

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    try {
        const std::string op = argv[1];
        const brick_data::Rows empty_rows = [](const brick_data::Visitor&) {};
        const brick_miner::records::Groups empty_groups;
        if (op == "group_rows" && argc == 4) {
            brick_miner::records::group_rows(empty_rows, argv[2], argv[3]);
        } else if (op == "aggregate_groups" && argc == 5) {
            brick_miner::records::aggregate_groups(empty_groups, argv[2], std::stoul(argv[3]), argv[4]);
        } else if (op == "select_group_row" && argc == 5) {
            brick_miner::records::select_group_row(empty_groups, argv[2], argv[3], argv[4]);
        } else return 2;
    } catch (const std::exception& e) {
        std::cout << e.what() << '\n';
        return 1;
    }
}
