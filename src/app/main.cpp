#include "app/workflow.hpp"

#include <iostream>
#include <string_view>

namespace {

int help(std::ostream& out, int status) {
    out << "terrain plan SURVEY_DIRECTORY\n"
        << "terrain reconstruct SURVEY_DIRECTORY NEW_SNAPSHOT_DIRECTORY\n"
        << "terrain verify SURVEY_DIRECTORY SNAPSHOT_DIRECTORY\n"
        << "terrain compare OLD_SURVEY OLD_SNAPSHOT NEW_SURVEY NEW_SNAPSHOT\n";
    return status;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        return help(std::cerr, 64);
    }
    const std::string_view action = argv[1];
    try {
        if (action == "--help" && argc == 2) {
            return help(std::cout, 0);
        }
        if (action == "plan" && argc == 3) {
            terrain::plan(argv[2], std::cout);
        } else if (action == "reconstruct" && argc == 4) {
            terrain::deliver(argv[2], argv[3], std::cout);
        } else if (action == "verify" && argc == 4) {
            terrain::verify(argv[2], argv[3], std::cout);
        } else if (action == "compare" && argc == 6) {
            terrain::compare(argv[2], argv[3], argv[4], argv[5], std::cout);
        } else {
            return help(std::cerr, 64);
        }
    } catch (const terrain::InputError& error) {
        std::cerr << "invalid data: " << error.what() << '\n';
        return 65;
    } catch (const terrain::SolveError& error) {
        std::cerr << "numerical failure: " << error.what() << '\n';
        return 70;
    } catch (const terrain::DeliveryError& error) {
        std::cerr << "snapshot failure: " << error.what() << '\n';
        return 73;
    } catch (const terrain::fs::filesystem_error& error) {
        std::cerr << "filesystem failure: " << error.what() << '\n';
        return 74;
    } catch (const std::exception& error) {
        std::cerr << "unexpected failure: " << error.what() << '\n';
        return 70;
    }
    return 0;
}
