// performance_bot.cpp
// This bot is designed to measure client-side latency and throughput by sendig answers randomly to the questions from server
// At the end of its run, it prints the results.
// Compile: g++ -std=c++17 -pthread performance_bot.cpp -o performance_bot

using namespace std;
#include <iostream>
#include <string>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <vector>
#include <queue>
#include <numeric>
#include <chrono>
#include <map>
#include <arpa/inet.h>
#include <unistd.h>
#include "json.hpp" 

using json = nlohmann::json;
using high_res_clock = chrono::high_resolution_clock;

bool send_json(int sock, const json &j, long &bytes_sent) {
    string s = j.dump();
    s.push_back('\n');
    bytes_sent += s.size(); // Track bytes for throughput
    ssize_t n = send(sock, s.c_str(), s.size(), 0);
    return (n == (ssize_t)s.size());
}

bool recv_json_from_buf(string &buf, json &out) {
    size_t pos = buf.find('\n');
    if (pos == string::npos) return false;
    string line = buf.substr(0, pos);
    buf.erase(0, pos + 1);
    try {
        out = json::parse(line);
        return true;
    } catch (...) {
        return false;
    }
}

int main(int argc, char** argv) {
    if(argc < 6) {
        cerr << "Usage: " << argv[0] << " SERVER_IP SERVER_PORT ROLL NAME GENRE\n";
        return 1;
    }
    string server_ip = argv[1];
    int server_port = stoi(argv[2]);
    string roll = argv[3];
    string name = argv[4]; 
    string genre = argv[5];
    srand(time(NULL) ^ getpid());  // so that aall clients give diff answers

    long total_bytes_sent = 0;
    long total_bytes_received = 0;
    double question_latency_ms = -1.0;
    vector<double> answer_latencies;
    queue<high_res_clock::time_point> answer_start_times_queue;
    
    auto quiz_start_time = high_res_clock::now(); // For overall duration
    
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if(sock < 0) { return 1; }
    sockaddr_in serv_addr;
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(server_port);
    inet_pton(AF_INET, server_ip.c_str(), &serv_addr.sin_addr);
    if(connect(sock, (struct sockaddr*)&serv_addr, sizeof(serv_addr)) < 0) {
        return 1;
    }

    json conn; conn["type"]="CONNECT"; conn["rollno"]=roll; conn["name"]=name; conn["genre"]=genre;
    auto connect_start_time = high_res_clock::now();
    send_json(sock, conn, total_bytes_sent);

    char buf[4096];
    string rbuf;
    while (true) {
        ssize_t n = recv(sock, buf, sizeof(buf), 0);
        if (n <= 0) break;
        
        rbuf.append(buf, buf + n);
        total_bytes_received += n;

        json obj;
        while (recv_json_from_buf(rbuf, obj)) {
            string type = obj.value("type", "");

            if (type == "QUESTION") {
                if (question_latency_ms < 0) { // First question received
                    auto now = high_res_clock::now();
                    question_latency_ms = chrono::duration<double, milli>(now - connect_start_time).count();
                }

                int qid = obj.value("qid", -1);
                this_thread::sleep_for(chrono::milliseconds(500 + (rand() % 1000))); 
                
                json ans_msg;
                ans_msg["type"] = "ANSWER";
                ans_msg["qid"] = qid;
                ans_msg["answer"] = string(1, 'A' + (rand() % 4));
                
                answer_start_times_queue.push(high_res_clock::now());
                send_json(sock, ans_msg, total_bytes_sent);

            } else if (type == "SCORE_UPDATE" || type == "LEADERBOARD_AND_SCORE_UPDATE") {
                if (!answer_start_times_queue.empty()) {
                    auto start_time = answer_start_times_queue.front();
                    answer_start_times_queue.pop();
                    auto now = high_res_clock::now();
                    double latency = chrono::duration<double, milli>(now - start_time).count();
                    answer_latencies.push_back(latency);
                }
            } else if (type == "KEEP_ALIVE") {
                json ok; ok["type"] = "ALIVE_OK";
                send_json(sock, ok, total_bytes_sent); 
            } else if (type == "END") {
                goto end_quiz; 
            }
        }
    }

end_quiz:
    close(sock);
    auto quiz_end_time = high_res_clock::now();
    double total_duration_s = chrono::duration<double>(quiz_end_time - quiz_start_time).count();

    double total_throughput_bps = 0;
    if (total_duration_s > 0) {
        total_throughput_bps = (total_bytes_sent + total_bytes_received) / total_duration_s;
    }

    double avg_answer_latency_ms = 0;
    if (!answer_latencies.empty()) {
        double sum = accumulate(answer_latencies.begin(), answer_latencies.end(), 0.0);
        avg_answer_latency_ms = sum / answer_latencies.size();
    }
    
    cout << name << ","<< question_latency_ms << ","<< avg_answer_latency_ms << ","<< total_throughput_bps<< endl;
    return 0;
}

