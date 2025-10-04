using namespace std;
#include <iostream>
#include <string>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <vector>
#include <queue>
#include <arpa/inet.h>
#include <unistd.h>
#include "json.hpp" 

using json = nlohmann::json;


mutex input_mtx;
condition_variable input_cv;
string shared_input_line;
atomic<bool> input_ready{false};

mutex msg_mtx;
condition_variable msg_cv;
queue<json> msg_queue;

bool send_json(int sock, const json &j) {
    string s = j.dump();
    s.push_back('\n');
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

void input_handler_thread() {
    string line;
    while (getline(cin, line)) {
        unique_lock<mutex> lk(input_mtx);
        shared_input_line = line;
        input_ready = true;
        lk.unlock();
        input_cv.notify_one();
    }
}


void receiver_thread(int sock) {
    char buf[4096];
    string rbuf;
    while (true) {
        ssize_t n = recv(sock, buf, sizeof(buf), 0);
        if (n <= 0) {
            cout << "Connection closed by server.\n";
            json end_msg;
            end_msg["type"] = "FATAL_ERROR";
            lock_guard<mutex> lk(msg_mtx);
            msg_queue.push(end_msg);
            msg_cv.notify_one();
            break;
        }
        rbuf.append(buf, buf + n);
        json obj;
        while (recv_json_from_buf(rbuf, obj)) {
            string type = obj.value("type", "");
            if (type == "KEEP_ALIVE") {
                json ok;
                ok["type"] = "ALIVE_OK";
                send_json(sock, ok);
            } else {
                lock_guard<mutex> lk(msg_mtx);
                msg_queue.push(obj);
                msg_cv.notify_one();
            }
        }
    }
}

int main(int argc, char** argv) {
    if(argc < 6) {
        cerr << "Usage: " << argv[0] << " SERVER_IP SERVER_PORT ROLL NAME GENRE\n";
        cerr << "Example: " << argv[0] << " 192.168.50.111 12052 ee22btech11052 Sujal science\n";
        return 1;
    }
    string server_ip = argv[1];
    int server_port = stoi(argv[2]);
    string roll = argv[3];
    string name = argv[4]; 
    string genre = argv[5];

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if(sock < 0) { perror("socket"); return 1; }

 
    struct linger so_linger;
    so_linger.l_onoff = 1;  
    so_linger.l_linger = 0; 
    setsockopt(sock, SOL_SOCKET, SO_LINGER, &so_linger, sizeof(so_linger));

    sockaddr_in serv_addr;
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(server_port);
    if(inet_pton(AF_INET, server_ip.c_str(), &serv_addr.sin_addr) <= 0) {
        cerr << "Invalid address\n"; return 1;
    }
    if(connect(sock, (struct sockaddr*)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("connect"); return 1;
    }
    
    thread(input_handler_thread).detach();
    thread(receiver_thread, sock).detach();

    json conn; conn["type"]="CONNECT"; conn["rollno"]=roll; conn["name"]=name; conn["genre"]=genre;
    send_json(sock, conn);

    while (true) {
        unique_lock<mutex> lk(msg_mtx);
        msg_cv.wait(lk, [] { return !msg_queue.empty(); });

        json obj = msg_queue.front();
        msg_queue.pop();
        lk.unlock();

        string type = obj.value("type", "");

        if(type == "QUESTION") {
            int qid = obj.value("qid", -1);
            string q = obj.value("q", "");
            auto options = obj.value("options", json::array());

            cout << "\nQUESTION #" << qid+1 << "\n";
            cout << q << "\n";
            for (auto &o: options) cout << o.get<string>() << "\n";
            cout << "Your answer (A/B/C/D) or type /leaderboard (10s to answer): " << flush;

            string ans;
            unique_lock<mutex> input_lk(input_mtx);
            if (input_cv.wait_for(input_lk, chrono::seconds(10), []{ return input_ready.load(); })) {
                ans = shared_input_line;
                input_ready = false;
            } else {
                ans = "Z";
                cout << "\n[INFO] Time's up on "<<qid+1<<"! Automatically sending Z as answer.\n";
            }
            input_lk.unlock();

            json j;
            if(ans.find("/leaderboard") != string::npos) {
                j["type"] = "ANSWER_AND_LEADERBOARD_REQUEST";
            } else {
                j["type"] = "ANSWER";
            }
            j["qid"] = qid;
            j["answer"] = ans;
            j["client"]=name;
            send_json(sock, j);
        } else if(type == "LEADERBOARD_AND_SCORE_UPDATE") {
            int sc = obj.value("score", 0);
            cout<<"\ncorrect ans is ->"<<obj.value("correct","")<<".\n";
            cout << "[SCORE] Your score: " << sc << "\n";
            cout << "Leaderboard:\n";
            for(auto &e: obj["board"]) {
                cout << e.value("rollno","") << " " << e.value("name","") << " -> " << e.value("score",0) << "\n";
            }
        } else if(type == "SCORE_UPDATE") {
            int sc = obj.value("score", 0);
            cout<<"\ncorrect ans is ->"<<obj.value("correct","")<<".\n";
            cout << "[SCORE] Your score: " << sc << "\n";
        } else if(type == "LEADERBOARD") {
            cout << "\nLeaderboard:\n";
            for(auto &e: obj["board"]) {
                cout << e.value("rollno","") << " " << e.value("name","") << " -> " << e.value("score",0) << "\n";
            }
        } else if(type == "INFO") {
            cout << "\n[INFO] " << obj.value("msg","") << "\n";
        } else if(type == "END" || type == "FATAL_ERROR") {
            if (type == "END") {
                 cout << obj.value("msg", "Quiz over") << "\n";
                 cout<<"Your final score is --> "<<obj.value("score",0)<<"\n";
            }
            close(sock);
            _exit(0);
        }
    }
    cout<<"exiting the client\n";
    exit(0);
    return 0;
}

