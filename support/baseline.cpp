#include <cstdlib>
#include <iostream>
#include <string>
#include "ftxui/dom/elements.hpp"
#include "ftxui/screen/screen.hpp"

std::string Row(ftxui::Screen& screen, int y) {
  std::string result;
  for (int x = 0; x < screen.dimx(); ++x) result += screen.CellAt(x, y).character;
  while (!result.empty() && result.back() == ' ') result.pop_back();
  return result;
}
void Check(bool condition, const char* message) {
  if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}
int main() {
  using namespace ftxui;
  auto a = Screen::Create(Dimension::Fixed(8), Dimension::Fixed(1));
  Render(a, text("hello"));
  Check(Row(a, 0) == "hello", "Existing text rendering");
  std::cout << "OBS text=" << Row(a, 0) << '\n';
  auto b = Screen::Create(Dimension::Fixed(5), Dimension::Fixed(3));
  Render(b, paragraph("one two"));
  Check(Row(b, 0) == "one" && Row(b, 1) == "two", "Existing ASCII word wrapping");
  std::cout << "OBS ascii=" << Row(b, 0) << "|" << Row(b, 1) << '\n';
  auto c = Screen::Create(Dimension::Fixed(4), Dimension::Fixed(3));
  Render(c, paragraph("中文测试"));
  std::cout << "OBS cjk=" << Row(c, 0) << "|" << Row(c, 1) << "|" << Row(c, 2) << '\n';
  auto d = Screen::Create(Dimension::Fixed(8), Dimension::Fixed(3));
  Render(d, paragraph("one\ntwo"));
  Check(Row(d, 0) == "one" && Row(d, 1) == "two", "Existing hard line break");
  std::cout << "OBS hard-break=" << Row(d, 0) << "|" << Row(d, 1) << '\n';
  std::cout << "CHECK_BASELINE_OK\n";
}
