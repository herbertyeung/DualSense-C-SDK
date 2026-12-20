#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include "camp.h"
#include <array>
#include <cctype>
#include <functional>
#include <iostream>
#include <thread>

namespace {
using namespace camp;
std::atomic<bool> stopping{false};
BOOL WINAPI interrupt(DWORD) { stopping = true; return TRUE; }

struct Site {
  Link link;
  std::string host, nonce;
  Clock::time_point active = Clock::now();
};

std::string resource(int id) {
  const auto file = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
  if (!file) return {};
  const auto data = LockResource(LoadResource(nullptr, file));
  return data ? std::string(static_cast<const char*>(data), SizeofResource(nullptr, file)) : std::string{};
}

std::string field(const std::string& request, std::string name) {
  const auto end = request.find("\r\n\r\n");
  if (end == std::string::npos) return {};
  auto headers = request.substr(0, end + 2);
  for (auto& c : headers) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  const auto start = headers.find("\r\n" + name + ": ");
  if (start == std::string::npos) return {};
  const auto offset = start + name.size() + 4;
  return request.substr(offset, headers.find("\r\n", offset) - offset);
}

bool reply(SOCKET client, const char* type, const std::string& body, bool keep = false) {
  const std::string response = std::string("HTTP/1.1 ") + (body.empty() ? "404 Not Found" : "200 OK")
    + "\r\nCache-Control: no-store\r\nContent-Type: " + type + "; charset=utf-8"
    + "\r\nContent-Security-Policy: default-src 'self'; style-src 'self' 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'"
    + "\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nConnection: "
    + (keep ? "keep-alive" : "close") + "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
  size_t sent = 0;
  while (sent < response.size()) {
    const int n = send(client, response.data() + sent, static_cast<int>(response.size() - sent), 0);
    if (n <= 0) return false;
    sent += n;
  }
  return keep;
}

bool respond(SOCKET client, const std::string& request, Site& site) {
  if (field(request, "host") != site.host) return false;
  const std::string first = request.substr(0, request.find("\r\n"));
  if (first == "GET / HTTP/1.1") {
    auto html = resource(101);
    const auto head = html.find("<head>");
    if (head == std::string::npos) return false;
    html.insert(head + 6, "<meta name=\"camp\" content=\"" + site.nonce + "\">");
    return reply(client, "text/html", html);
  }
  if (first == "GET /camp.css HTTP/1.1") return reply(client, "text/css", resource(102));
  if (first == "GET /game.js HTTP/1.1") return reply(client, "text/javascript", resource(103));
  if (first == "GET /scene.js HTTP/1.1") return reply(client, "text/javascript", resource(104));
  if (first == "GET /camp.js HTTP/1.1") return reply(client, "text/javascript", resource(105));
  if (first == "GET /orbit.js HTTP/1.1") return reply(client, "text/javascript", resource(106));
  if (first == "GET /interface.js HTTP/1.1") return reply(client, "text/javascript", resource(107));
  if (first == "GET /dualsense.js HTTP/1.1") return reply(client, "text/javascript", resource(108));
  if (first == "GET /browser.js HTTP/1.1") return reply(client, "text/javascript", resource(109));
  Command command;
  if (first != "POST /frame HTTP/1.1" || field(request,"origin") != "http://" + site.host ||
      field(request,"x-camp") != site.nonce || !command.read(field(request, "x-play"))) {
    return reply(client, "text/plain", {});
  }
  site.active = Clock::now();
  return reply(client, "application/json", site.link.exchange(command, site.active).json(), true);
}

struct Client {
  SOCKET socket = INVALID_SOCKET;
  std::string request;
  Clock::time_point updated{};
  void close() {
    if (socket != INVALID_SOCKET) closesocket(socket);
    socket = INVALID_SOCKET;
    request.clear();
  }
  void read(Site& site) {
    char buffer[2048];
    const int n = recv(socket, buffer, sizeof(buffer), 0);
    if (n <= 0 || request.size() + n > 8192) return close();
    updated = Clock::now();
    request.append(buffer, n);
    if (request.find("\r\n\r\n") == std::string::npos) return;
    if (!respond(socket, request, site)) close();
    request.clear();
  }
};

void acceptClient(SOCKET listener, std::array<Client,8>& clients) {
  SOCKET next = accept(listener, nullptr, nullptr);
  if (next == INVALID_SOCKET) return;
  for (auto& client : clients) {
    if (client.socket != INVALID_SOCKET) continue;
    DWORD timeout = 500;
    setsockopt(next, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    client.socket = next;
    client.updated = Clock::now();
    return;
  }
  closesocket(next);
}

void serve(SOCKET listener, Site& site) {
  std::array<Client,8> clients;
  while (!stopping && Clock::now() - site.active < 60s) {
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(listener, &readable);
    for (auto& client : clients) {
      if (Clock::now() - client.updated > 3s) client.close();
      if (client.socket != INVALID_SOCKET) FD_SET(client.socket, &readable);
    }
    timeval timeout{0,50000};
    if (select(0, &readable, nullptr, nullptr, &timeout) == SOCKET_ERROR) break;
    for (auto& client : clients) {
      if (client.socket != INVALID_SOCKET && FD_ISSET(client.socket, &readable)) client.read(site);
    }
    if (FD_ISSET(listener, &readable)) acceptClient(listener, clients);
  }
  for (auto& client : clients) client.close();
}

bool start(SOCKET listener, Site& site) {
  GUID guid{};
  if (FAILED(CoCreateGuid(&guid))) return false;
  const auto* bytes = reinterpret_cast<const unsigned char*>(&guid);
  constexpr char digits[] = "0123456789abcdef";
  for (size_t i=0; i<sizeof(guid); ++i) {
    site.nonce += digits[bytes[i] >> 4];
    site.nonce += digits[bytes[i] & 15];
  }
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int length = sizeof(addr);
  if (bind(listener, reinterpret_cast<sockaddr*>(&addr), length) || listen(listener, 8) ||
      getsockname(listener, reinterpret_cast<sockaddr*>(&addr), &length)) return false;
  site.host = "127.0.0.1:" + std::to_string(ntohs(addr.sin_port));
  return true;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc > 2 || (argc == 2 && std::string(argv[1]) != "--no-browser")) {
    std::cerr << "Usage: dualsense_camp [--no-browser]\n";
    return 2;
  }
  WSADATA winsock{};
  if (WSAStartup(MAKEWORD(2,2), &winsock)) return 1;
  Site site;
  SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (listener == INVALID_SOCKET || !start(listener, site)) {
    std::cerr << "Cannot start the local camp server. Check loopback availability.\n";
    WSACleanup();
    return 1;
  }
  SetConsoleCtrlHandler(interrupt, TRUE);
  const auto url = "http://" + site.host + "/";
  std::cout << "Firefly Camp   " << url << "\nPress Ctrl+C to exit. Stops after 60 seconds without the page.\n" << std::flush;
  std::thread controller(runController, std::ref(site.link), std::cref(stopping));
  if (argc == 1) ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  serve(listener, site);
  stopping = true;
  controller.join();
  closesocket(listener);
  WSACleanup();
}
