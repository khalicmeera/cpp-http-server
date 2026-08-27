# C++ HTTP Server

A lightweight HTTP server built from scratch in C++ on Linux.

## Features

- TCP socket networking
- Non-blocking sockets
- Linux epoll event handling
- Thread pool for client processing
- HTTP request parsing
- HTTP request buffering
- Static file serving
- MIME type detection
- Query-string handling
- HTTP status codes
- Directory traversal protection
- Graceful shutdown with SIGINT/SIGTERM
- CMake build system

## Architecture

```text
Client
   |
   v
TCP Socket
   |
   v
Non-blocking Socket
   |
   v
epoll Event Loop
   |
   v
Thread Pool
   |
   v
HTTP Request Buffer
   |
   v
HTTP Parser
   |
   v
Path Validation
   |
   v
Static File Loader
   |
   v
HTTP Response
