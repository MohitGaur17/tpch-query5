#ifndef QUERY5_HPP
#define QUERY5_HPP

#include <string>
#include <vector>
#include <map>

// Customer table
struct Customer {
    int custkey;
    int nationkey;
};

// Orders table
struct OrderRecord {
    int orderkey;
    int custkey;
    std::string orderdate;
};

// Lineitem table
struct LineItem {
    int orderkey;
    int suppkey;
    double revenue;
};

// Supplier table
struct Supplier {
    int suppkey;
    int nationkey;
};

// Nation table
struct Nation {
    int nationkey;
    std::string name;
    int regionkey;
};

// Region table
struct Region {
    int regionkey;
    std::string name;
};

// Parse command-line arguments
bool parseArgs(
    int argc,
    char* argv[],
    std::string& r_name,
    std::string& start_date,
    std::string& end_date,
    int& num_threads,
    std::string& table_path,
    std::string& result_path
);

// Read TPC-H data
bool readTPCHData(
    const std::string& table_path,
    int num_threads,
    std::vector<Customer>& customer_data,
    std::vector<std::vector<OrderRecord>>& orders_data,
    std::vector<std::vector<LineItem>>& lineitem_data,
    std::vector<Supplier>& supplier_data,
    std::vector<Nation>& nation_data,
    std::vector<Region>& region_data
);

// Execute Query 5 using multithreading
bool executeQuery5(
    const std::string& r_name,
    const std::string& start_date,
    const std::string& end_date,
    int num_threads,
    const std::vector<Customer>& customer_data,
    const std::vector<std::vector<OrderRecord>>& orders_data,
    const std::vector<std::vector<LineItem>>& lineitem_data,
    const std::vector<Supplier>& supplier_data,
    const std::vector<Nation>& nation_data,
    const std::vector<Region>& region_data,
    std::map<std::string, double>& results
);

// Write query results
bool outputResults(
    const std::string& result_path,
    const std::map<std::string, double>& results
);

#endif
