#include <iostream>
#include <fstream>
#include <string>
#include <sstream>
#include <thread>
#include <vector>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <unordered_map>
#include <cstring>
#include <cerrno>
#include <csignal>
#include <atomic>

#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/epoll.h>

const int PORT = 8080;
const int MAX_EVENTS = 64;
const int BUFFER_SIZE = 4096;
const int THREAD_COUNT = 4;
const int MAX_REQUEST_SIZE = 8192;


// ========================================
// Global shutdown flag
// ========================================

std::atomic<bool> server_running(true);


// ========================================
// Signal handler
// ========================================

void handle_signal(int signal) {

    if (signal == SIGINT || signal == SIGTERM) {

        server_running = false;

        std::cout
            << "\nShutdown signal received.\n";
    }
}


// ========================================
// Make socket non-blocking
// ========================================

bool set_non_blocking(int fd) {

    int flags = fcntl(fd, F_GETFL, 0);

    if (flags == -1) {
        return false;
    }

    return fcntl(
        fd,
        F_SETFL,
        flags | O_NONBLOCK
    ) != -1;
}


// ========================================
// Send all data
// ========================================

bool send_all(
    int client_fd,
    const std::string& data
) {

    size_t total_sent = 0;

    while (total_sent < data.size()) {

        ssize_t bytes_sent = send(
            client_fd,
            data.data() + total_sent,
            data.size() - total_sent,
            0
        );

        if (bytes_sent > 0) {

            total_sent += bytes_sent;
        }
        else if (bytes_sent == -1) {

            if (errno == EINTR) {
                continue;
            }

            std::cerr
                << "send() failed.\n";

            return false;
        }
        else {

            return false;
        }
    }

    return true;
}


// ========================================
// Get MIME type
// ========================================

std::string get_content_type(
    const std::string& path
) {

    if (path.ends_with(".html")) {
        return "text/html";
    }

    if (path.ends_with(".css")) {
        return "text/css";
    }

    if (path.ends_with(".js")) {
        return "application/javascript";
    }

    if (path.ends_with(".txt")) {
        return "text/plain";
    }

    if (path.ends_with(".json")) {
        return "application/json";
    }

    if (path.ends_with(".png")) {
        return "image/png";
    }

    if (
        path.ends_with(".jpg") ||
        path.ends_with(".jpeg")
    ) {
        return "image/jpeg";
    }

    if (path.ends_with(".svg")) {
        return "image/svg+xml";
    }

    return "application/octet-stream";
}


// ========================================
// Send HTTP response
// ========================================

bool send_response(
    int client_fd,
    const std::string& status,
    const std::string& content_type,
    const std::string& body
) {

    std::string response =
        "HTTP/1.1 " + status + "\r\n"
        "Content-Type: " + content_type + "\r\n"
        "Content-Length: " +
            std::to_string(body.size()) +
        "\r\n"
        "Connection: close\r\n"
        "\r\n" +
        body;

    return send_all(
        client_fd,
        response
    );
}


// ========================================
// Process HTTP request
// ========================================

void process_request(
    int client_fd,
    const std::string& request
) {

    std::cout
        << "\nComplete HTTP request received:\n"
        << request
        << "\n";


    std::istringstream request_stream(request);

    std::string method;
    std::string target;
    std::string version;

    request_stream
        >> method
        >> target
        >> version;


    // ====================================
    // Validate request line
    // ====================================

    if (
        method.empty() ||
        target.empty() ||
        version.empty()
    ) {

        send_response(
            client_fd,
            "400 Bad Request",
            "text/html",
            "<h1>400 Bad Request</h1>"
        );

        return;
    }


    // ====================================
    // Validate HTTP version
    // ====================================

    if (
        version != "HTTP/1.0" &&
        version != "HTTP/1.1"
    ) {

        send_response(
            client_fd,
            "400 Bad Request",
            "text/html",
            "<h1>400 Bad Request</h1>"
        );

        return;
    }


    // ====================================
    // Only GET
    // ====================================

    if (method != "GET") {

        send_response(
            client_fd,
            "405 Method Not Allowed",
            "text/html",
            "<h1>405 Method Not Allowed</h1>"
        );

        return;
    }


    // ====================================
    // Remove query string
    // ====================================

    std::string path = target;

    std::size_t query_position =
        path.find('?');

    if (
        query_position !=
        std::string::npos
    ) {

        path =
            path.substr(
                0,
                query_position
            );
    }


    // ====================================
    // Validate path
    // ====================================

    if (
        path.empty() ||
        path[0] != '/'
    ) {

        send_response(
            client_fd,
            "400 Bad Request",
            "text/html",
            "<h1>400 Bad Request</h1>"
        );

        return;
    }


    // ====================================
    // Root path
    // ====================================

    if (path == "/") {
        path = "/index.html";
    }


    // ====================================
    // Path traversal protection
    // ====================================

    if (
        path.find("..") != std::string::npos ||
        path.find('\\') != std::string::npos
    ) {

        send_response(
            client_fd,
            "403 Forbidden",
            "text/html",
            "<h1>403 Forbidden</h1>"
        );

        return;
    }


    // ====================================
    // Build file path
    // ====================================

    std::string file_path =
        "www" + path;


    // ====================================
    // Open file
    // ====================================

    std::ifstream file(file_path);

    if (!file.is_open()) {

        send_response(
            client_fd,
            "404 Not Found",
            "text/html",
            "<h1>404 Not Found</h1>"
            "<p>The requested file was not found.</p>"
        );

        return;
    }


    // ====================================
    // Read file
    // ====================================

    std::string body(
        (std::istreambuf_iterator<char>(file)),
        std::istreambuf_iterator<char>()
    );

    file.close();


    // ====================================
    // Content type
    // ====================================

    std::string content_type =
        get_content_type(path);


    // ====================================
    // Send response
    // ====================================

    if (
        !send_response(
            client_fd,
            "200 OK",
            content_type,
            body
        )
    ) {

        std::cerr
            << "Failed to send response.\n";
    }
    else {

        std::cout
            << "HTTP response sent successfully.\n";
    }
}


// ========================================
// Thread Pool
// ========================================

class ThreadPool {

private:

    std::vector<std::thread> workers;

    std::queue<int> task_queue;

    std::mutex queue_mutex;

    std::condition_variable condition;

    bool stop = false;


public:

    ThreadPool(size_t thread_count) {

        for (
            size_t i = 0;
            i < thread_count;
            ++i
        ) {

            workers.emplace_back(
                [this]() {

                    while (true) {

                        int client_fd;

                        {
                            std::unique_lock<
                                std::mutex
                            > lock(queue_mutex);

                            condition.wait(
                                lock,
                                [this]() {
                                    return
                                        stop ||
                                        !task_queue.empty();
                                }
                            );

                            if (
                                stop &&
                                task_queue.empty()
                            ) {
                                return;
                            }

                            client_fd =
                                task_queue.front();

                            task_queue.pop();
                        }


                        // Process client
                        handle_client(client_fd);
                    }
                }
            );
        }
    }


    // ====================================
    // Add client to queue
    // ====================================

    void enqueue(int client_fd) {

        {
            std::lock_guard<
                std::mutex
            > lock(queue_mutex);

            if (stop) {

                close(client_fd);

                return;
            }

            task_queue.push(client_fd);
        }

        condition.notify_one();
    }


    // ====================================
    // Stop thread pool
    // ====================================

    void shutdown() {

        {
            std::lock_guard<
                std::mutex
            > lock(queue_mutex);

            stop = true;
        }

        condition.notify_all();

        for (
            std::thread& worker :
            workers
        ) {

            if (worker.joinable()) {
                worker.join();
            }
        }
    }


    ~ThreadPool() {

        shutdown();
    }


private:

    // ====================================
    // Handle client
    // ====================================

    void handle_client(int client_fd) {

        std::string request_buffer;

        char buffer[BUFFER_SIZE];


        // ==================================
        // Receive until headers complete
        // ==================================

        while (true) {

            ssize_t bytes_received =
                recv(
                    client_fd,
                    buffer,
                    sizeof(buffer),
                    0
                );


            if (bytes_received > 0) {

                request_buffer.append(
                    buffer,
                    bytes_received
                );


                // Request too large
                if (
                    request_buffer.size() >
                    MAX_REQUEST_SIZE
                ) {

                    send_response(
                        client_fd,
                        "413 Payload Too Large",
                        "text/html",
                        "<h1>413 Payload Too Large</h1>"
                    );

                    close(client_fd);

                    return;
                }


                // Headers complete
                if (
                    request_buffer.find(
                        "\r\n\r\n"
                    ) != std::string::npos
                ) {

                    break;
                }

                continue;
            }


            if (bytes_received == 0) {

                close(client_fd);

                return;
            }


            if (errno == EINTR) {
                continue;
            }


            if (
                errno == EAGAIN ||
                errno == EWOULDBLOCK
            ) {

                std::this_thread::yield();

                continue;
            }


            std::cerr
                << "recv() failed.\n";

            close(client_fd);

            return;
        }


        // Process request
        process_request(
            client_fd,
            request_buffer
        );


        // Close connection
        close(client_fd);
    }
};


// ========================================
// Main
// ========================================

int main() {

    // ====================================
    // Register signal handlers
    // ====================================

    std::signal(
        SIGINT,
        handle_signal
    );

    std::signal(
        SIGTERM,
        handle_signal
    );


    // ====================================
    // Create server socket
    // ====================================

    int server_fd = socket(
        AF_INET,
        SOCK_STREAM,
        0
    );

    if (server_fd == -1) {

        std::cerr
            << "Failed to create socket.\n";

        return 1;
    }


    // ====================================
    // Reuse address
    // ====================================

    int opt = 1;

    if (
        setsockopt(
            server_fd,
            SOL_SOCKET,
            SO_REUSEADDR,
            &opt,
            sizeof(opt)
        ) == -1
    ) {

        std::cerr
            << "setsockopt failed.\n";

        close(server_fd);

        return 1;
    }


    // ====================================
    // Non-blocking server socket
    // ====================================

    if (
        !set_non_blocking(
            server_fd
        )
    ) {

        std::cerr
            << "Failed to make server socket non-blocking.\n";

        close(server_fd);

        return 1;
    }


    // ====================================
    // Configure server address
    // ====================================

    sockaddr_in server_address{};

    server_address.sin_family =
        AF_INET;

    server_address.sin_addr.s_addr =
        INADDR_ANY;

    server_address.sin_port =
        htons(PORT);


    // ====================================
    // Bind
    // ====================================

    if (
        bind(
            server_fd,
            reinterpret_cast<
                sockaddr*
            >(&server_address),
            sizeof(server_address)
        ) == -1
    ) {

        std::cerr
            << "Bind failed.\n";

        close(server_fd);

        return 1;
    }


    // ====================================
    // Listen
    // ====================================

    if (
        listen(
            server_fd,
            128
        ) == -1
    ) {

        std::cerr
            << "Listen failed.\n";

        close(server_fd);

        return 1;
    }


    std::cout
        << "Server listening on port "
        << PORT
        << "...\n";


    // ====================================
    // Create epoll
    // ====================================

    int epoll_fd =
        epoll_create1(0);

    if (epoll_fd == -1) {

        std::cerr
            << "epoll_create1 failed.\n";

        close(server_fd);

        return 1;
    }


    // ====================================
    // Add server socket
    // ====================================

    epoll_event server_event{};

    server_event.events =
        EPOLLIN;

    server_event.data.fd =
        server_fd;

    if (
        epoll_ctl(
            epoll_fd,
            EPOLL_CTL_ADD,
            server_fd,
            &server_event
        ) == -1
    ) {

        std::cerr
            << "Failed to add server socket to epoll.\n";

        close(epoll_fd);
        close(server_fd);

        return 1;
    }


    // ====================================
    // Thread pool
    // ====================================

    ThreadPool thread_pool(
        THREAD_COUNT
    );

    std::cout
        << "Thread pool created with "
        << THREAD_COUNT
        << " workers.\n";


    // ====================================
    // Event loop
    // ====================================

    epoll_event events[MAX_EVENTS];

    while (server_running) {

        int event_count =
            epoll_wait(
                epoll_fd,
                events,
                MAX_EVENTS,
                1000
            );


        // ==================================
        // Interrupted / timeout
        // ==================================

        if (event_count == -1) {

            if (errno == EINTR) {
                continue;
            }

            std::cerr
                << "epoll_wait failed.\n";

            break;
        }


        if (event_count == 0) {
            continue;
        }


        // ==================================
        // Process events
        // ==================================

        for (
            int i = 0;
            i < event_count;
            ++i
        ) {

            int current_fd =
                events[i].data.fd;


            // ==================================
            // New connection
            // ==================================

            if (
                current_fd ==
                server_fd
            ) {

                while (server_running) {

                    sockaddr_in client_address{};

                    socklen_t client_address_length =
                        sizeof(client_address);

                    int client_fd =
                        accept(
                            server_fd,
                            reinterpret_cast<
                                sockaddr*
                            >(&client_address),
                            &client_address_length
                        );


                    if (client_fd == -1) {

                        if (
                            errno == EAGAIN ||
                            errno == EWOULDBLOCK
                        ) {
                            break;
                        }

                        if (errno == EINTR) {
                            continue;
                        }

                        std::cerr
                            << "accept() failed.\n";

                        break;
                    }


                    // Make client non-blocking
                    if (
                        !set_non_blocking(
                            client_fd
                        )
                    ) {

                        std::cerr
                            << "Failed to make client non-blocking.\n";

                        close(client_fd);

                        continue;
                    }


                    // Add client to epoll
                    epoll_event client_event{};

                    client_event.events =
                        EPOLLIN;

                    client_event.data.fd =
                        client_fd;

                    if (
                        epoll_ctl(
                            epoll_fd,
                            EPOLL_CTL_ADD,
                            client_fd,
                            &client_event
                        ) == -1
                    ) {

                        std::cerr
                            << "Failed to add client to epoll.\n";

                        close(client_fd);

                        continue;
                    }


                    std::cout
                        << "New client connected. FD: "
                        << client_fd
                        << "\n";
                }
            }


            // ==================================
            // Existing client
            // ==================================

            else {

                int client_fd =
                    current_fd;


                // Remove from epoll
                epoll_ctl(
                    epoll_fd,
                    EPOLL_CTL_DEL,
                    client_fd,
                    nullptr
                );


                // Give client to worker
                thread_pool.enqueue(
                    client_fd
                );
            }
        }
    }


    // ====================================
    // Shutdown
    // ====================================

    std::cout
        << "Stopping server...\n";


    close(epoll_fd);
    close(server_fd);


    thread_pool.shutdown();


    std::cout
        << "Server stopped cleanly.\n";


    return 0;
}