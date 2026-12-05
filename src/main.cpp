
#include "query5.hpp"

#include <iostream>
#include <string>
#include <vector>
#include <map>
#include <chrono>
#include <iomanip>

int main(int argc, char* argv[]) {
    std::string r_name;
    std::string start_date;
    std::string end_date;
    std::string table_path;
    std::string result_path;

    int num_threads = 0;

    // Parse command-line arguments.
    if (!parseArgs(
            argc, argv,
            r_name, start_date, end_date,
            num_threads, table_path, result_path)) {
        std::cerr << "Failed to parse command line arguments.\n";
        return 1;
    }

    // Prepare table containers.
    std::vector<std::map<std::string, std::string>> customer_data;
    std::vector<std::map<std::string, std::string>> orders_data;
    std::vector<std::map<std::string, std::string>> lineitem_data;
    std::vector<std::map<std::string, std::string>> supplier_data;
    std::vector<std::map<std::string, std::string>> nation_data;
    std::vector<std::map<std::string, std::string>> region_data;

    // Measure data-loading time.
    auto load_start = std::chrono::steady_clock::now();

    if (!readTPCHData(
            table_path,
            customer_data, orders_data, lineitem_data,
            supplier_data, nation_data, region_data)) {
        std::cerr << "Failed to read TPCH data.\n";
        return 1;
    }

    auto load_end = std::chrono::steady_clock::now();

    // Measure query execution time.
    std::map<std::string, double> results;

    auto query_start = std::chrono::steady_clock::now();

    if (!executeQuery5(
            r_name, start_date, end_date, num_threads,
            customer_data, orders_data, lineitem_data,
            supplier_data, nation_data, region_data, results)) {
        std::cerr << "Failed to execute TPCH Query 5.\n";
        return 1;
    }

    auto query_end = std::chrono::steady_clock::now();

    // Measure result-writing time.
    auto output_start = std::chrono::steady_clock::now();

    if (!outputResults(result_path, results)) {
        std::cerr << "Failed to output results.\n";
        return 1;
    }

    auto output_end = std::chrono::steady_clock::now();

    // Calculate timings in seconds.
    double load_time =
        std::chrono::duration<double>(load_end - load_start).count();

    double query_time =
        std::chrono::duration<double>(query_end - query_start).count();

    double output_time =
        std::chrono::duration<double>(output_end - output_start).count();

    double total_time = load_time + query_time + output_time;

    std::cout << "\n========== PERFORMANCE REPORT ==========\n";
    std::cout << "Threads              : " << num_threads << '\n';

    std::cout << std::fixed << std::setprecision(3);

    std::cout << "Data loading time    : "
              << load_time << " seconds\n";

    std::cout << "Query execution time : "
              << query_time << " seconds\n";

    std::cout << "Result output time   : "
              << output_time << " seconds\n";

    std::cout << "Total measured time  : "
              << total_time << " seconds\n";

    std::cout << "=========================================\n";
    std::cout << "TPCH Query 5 completed successfully.\n";

    return 0;
}
