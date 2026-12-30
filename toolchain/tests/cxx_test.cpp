// Checks the C++ library on Minimal-OS.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <ranges>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
static int bad;
#define CHECK(x) do { if (!(x)) { bad++; std::cout << "  FAIL line " << __LINE__ << ": " #x << std::endl; } } while (0)
static int built;
struct Global { Global() { built = 5; } } global;
struct Base { virtual ~Base() = default; virtual int f() const { return 1; } };
struct Derived : Base { int f() const override { return 2; } };
struct Raii { int &n; ~Raii() { n++; } };
static int thrower(int depth, int &n) { Raii r{n}; if (!depth) throw std::runtime_error("deep"); return thrower(depth - 1, n) + 1; }
int main()
{
	std::cout << "CXX language" << std::endl;
	CHECK(built == 5);
	int n = 0;
	try { thrower(20, n); CHECK(false); } catch (const std::exception &e) { CHECK(std::string(e.what()) == "deep"); }
	CHECK(n == 21);
	std::unique_ptr<Base> b = std::make_unique<Derived>();
	CHECK(b->f() == 2 && dynamic_cast<Derived *>(b.get()) && typeid(*b) == typeid(Derived));
	try { std::vector<int>().at(3); CHECK(false); } catch (const std::out_of_range &) {}
	CHECK(std::format("{:>6.2f}|{:x}|{}", 3.14159, 255, "ok") == "  3.14|ff|ok");
	std::map<std::string, int> m{{"b", 2}, {"a", 1}};
	std::ostringstream o; for (auto &[k, v] : m) o << k << v; CHECK(o.str() == "a1b2");
	auto v = std::views::iota(1, 11) | std::views::filter([](int i) { return i % 2; }); int sum = 0; for (int i : v) sum += i; CHECK(sum == 25);
	CHECK(std::regex_match("abc123", std::regex("[a-z]+[0-9]+")));
	std::cout << "CXX threads" << std::endl;
	std::mutex mu; long total = 0; std::vector<std::thread> t;
	for (int i = 0; i < 4; i++) t.emplace_back([&] { for (int j = 0; j < 10000; j++) { std::lock_guard g(mu); total++; } });
	for (auto &x : t) x.join();
	CHECK(total == 40000);
	auto fut = std::async(std::launch::async, [] { throw std::logic_error("async"); return 1; });
	try { fut.get(); CHECK(false); } catch (const std::logic_error &) {}
	std::cout << "CXX files" << std::endl;
	namespace fs = std::filesystem;
	fs::create_directories("/tmp/cx/a/b");
	{ std::ofstream f("/tmp/cx/a/t.txt"); for (int i = 0; i < 1000; i++) f << i << '\n'; }
	{ std::ifstream f("/tmp/cx/a/t.txt"); int x, c = 0; while (f >> x) c += x == c ? 1 : 0; CHECK(c == 1000); }
	CHECK(fs::file_size("/tmp/cx/a/t.txt") == 3890);
	int entries = 0; for (auto &e : fs::recursive_directory_iterator("/tmp/cx")) { (void)e; entries++; } CHECK(entries == 3);
	fs::copy_file("/tmp/cx/a/t.txt", "/tmp/cx/c.txt"); CHECK(fs::file_size("/tmp/cx/c.txt") == 3890);
	CHECK(fs::remove_all("/tmp/cx") == 5 && !fs::exists("/tmp/cx"));
	auto t0 = std::chrono::steady_clock::now(); std::this_thread::sleep_for(std::chrono::milliseconds(10)); CHECK(std::chrono::steady_clock::now() - t0 >= std::chrono::milliseconds(9));
	std::random_device rd; std::mt19937 g(rd()); CHECK(g() != g());
	std::cout << (bad ? "CXX FAIL" : "CXX PASS") << std::endl;
	return bad != 0;
}
