// quiz_server.cpp
// Compile: g++ -std=c++17 quiz_server-b.cpp -o quiz_server-b -pthread -lcurl
using namespace std;
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include <bits/stdc++.h>
#include <curl/curl.h>
#include "json.hpp" 

using json = nlohmann::json;
using namespace std::chrono_literals;

static const char* LLM_HOST = "192.168.50.142";
static const int   LLM_PORT = 25000;
static const int   MAX_CLIENTS = 10;
static const int   QUIZ_DURATION_SECONDS = 5 * 60; 
static const int   KEEP_ALIVE_INTERVAL = 5;
static const int   KEEP_ALIVE_TIMEOUT = 5;
static const auto CACHE_TTL = std::chrono::seconds(30);


struct ClientInfo {
    int sock;
    string rollno;
    string name;
    string genre;
    atomic<int> score;
    atomic<bool> active;
    std::chrono::steady_clock::time_point last_alive;
    vector<json> questions; 
    mutex m;
    string recv_buffer;
    bool from_cache;
    ClientInfo(): sock(-1), score(0), active(true) {}
};

struct CacheEntry {
    vector<json> questions;
    std::chrono::steady_clock::time_point timestamp;
};

mutex cache_mtx;
map<string, CacheEntry> quiz_cache; 
mutex generation_mtx;
map<string, shared_ptr<condition_variable>> generation_cvs;
mutex clients_mutex;
map<int, shared_ptr<ClientInfo>> clients_by_sock; 

struct QuizData {
    vector<json> questions;
    bool from_cache;
};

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

static size_t curl_write_cb(void *contents, size_t size, size_t nmemb, void *userp) {
    ((string*)userp)->append((char*)contents, size*nmemb);
    return size*nmemb;
}

bool reserveLLM(const string& rollno) {
    CURL* curl = curl_easy_init();
    if(!curl) return false;

    string url = string("http://") + LLM_HOST + ":" + to_string(LLM_PORT) + "/reserve";
    string json = "{ \"rollno\": \"" + rollno + "\" }";

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, json.c_str());

    CURLcode res = curl_easy_perform(curl);
    bool success = (res == CURLE_OK);

    if(res != CURLE_OK) {
        cerr << "Reservation failed: " << curl_easy_strerror(res) << endl;
    }

    curl_easy_cleanup(curl);
    curl_slist_free_all(headers);

    return success;
}


QuizData fetch_questions_from_llm(const string& genre, int client_sock) {

    {
        lock_guard<mutex> lock(cache_mtx);
        auto it = quiz_cache.find(genre);
        if (it != quiz_cache.end()) {
            // entry exists, check its age
            auto now = chrono::steady_clock::now();
            auto age = chrono::duration_cast<chrono::minutes>(now - it->second.timestamp);

            if (age < CACHE_TTL) {
                json info;
                info["type"] = "INFO";
                info["msg"] = "Genre '" + genre + "' found in cache. Starting quiz.";
                send_json(client_sock, info);
                return {it->second.questions, true};
            } else {
                quiz_cache.erase(it);
            }
        }
    }

    // cache miss
    unique_lock<mutex> gen_lock(generation_mtx);
    if (generation_cvs.count(genre)) {
        auto cv = generation_cvs[genre];
        gen_lock.unlock();
        
        vector<json> cached_questions;
        {
            unique_lock<mutex> wait_lock(cache_mtx);
            cv->wait(wait_lock, [&]{ return quiz_cache.count(genre) > 0; });
            cached_questions = quiz_cache.at(genre).questions;
        }

        json info;
        info["type"] = "INFO";
        info["msg"] = "Quiz ready, starting quiz.";
        send_json(client_sock, info);
        return {cached_questions, true};
    } 
     else {
        auto cv = make_shared<condition_variable>();
        generation_cvs[genre] = cv;
        gen_lock.unlock();

        reserveLLM("ee22btech11052");
        string url = string("http://") + LLM_HOST + ":" + to_string(LLM_PORT) + "/generate_quiz";
        cout<<"url is,"<<url<<".\n";
        json payload;
        payload["rollno"] = "ee22btech11052";
        payload["messages"] = json::array();
        payload["messages"].push_back({
            {"role","system"},
            {"content",
            "You are a trivia generator. Given a genre, output exactly 10 multiple-choice "
            "questions. Each question must have 4 options (A, B, C, D) and one correct answer. "
            "Return ONLY valid JSON in the following format: {\"questions\":[{\"q\":\"...\",\"options\":[\"A) ...\",\"B) ...\",\"C) ...\",\"D) ...\"],\"a\":\"A\"}, ...] }"
            }
        });
        payload["messages"].push_back({{"role","user"},{"content", "Generate 10 MCQ trivia questions about " + genre + "."}});
        payload["temperature"] = 0.0;
        payload["max_tokens"] = 1200;

        CURL *curl = curl_easy_init();
        vector<json> out;
        if(!curl) {
            cerr << "curl init failed\n";
            return {out,false};
        }
        string readbuf;
        struct curl_slist *headers = nullptr;
        headers = curl_slist_append(headers, "Content-Type: application/json");
        string payload_str = payload.dump();

        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload_str.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)payload_str.size());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_cb);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &readbuf);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 1000L); //keeps checkon timeout

        CURLcode res = curl_easy_perform(curl);
        if(res != CURLE_OK) {
            cerr << "curl error: " << curl_easy_strerror(res) << "\n";
            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);
            return {out,false};
        }
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        cout<<readbuf.length()<<"\n";
        string quiz_text;
        try {
            json resp = json::parse(readbuf);
            if(resp.contains("choices") && !resp["choices"].empty() && resp["choices"][0].contains("message")) {
                quiz_text = resp["choices"][0]["message"]["content"].get<string>();
            } else {
                cerr << "Invalid LLM response format\n";
                return {out,false};
            }
        } catch(exception &e) {
            cerr << "Failed to parse LLM JSON: " << e.what() << "\n";
            return {out,false};
        }
        istringstream ss(quiz_text);
        string line;
        json current;
        while(getline(ss, line)) {
            while(!line.empty() && isspace(line[0])) line.erase(0,1);
            while(!line.empty() && isspace(line.back())) line.pop_back();
            if(line.empty()) continue;

            size_t dotPos = line.find('.');
            if(dotPos != string::npos && dotPos < 3 && isdigit(line[0])) {
                if(!current.empty()) out.push_back(current);
                current = json();
                current["q"] = line.substr(dotPos + 1);
                current["options"] = json::array();
                continue;
            }

            if(line.size() > 2 && line[1] == ')' && (line[0]=='A'||line[0]=='B'||line[0]=='C'||line[0]=='D')) {
                current["options"].push_back(line);
                continue;
            }

            string prefix = "Answer:";
            if(line.size() > prefix.size() && line.substr(0, prefix.size()) == prefix) {
                string ans = line.substr(prefix.size());
                while(!ans.empty() && isspace(ans[0])) ans.erase(0,1);
                while(!ans.empty() && isspace(ans.back())) ans.pop_back();

                if(ans.size() >= 2 && ans[1] == ')' && (ans[0]=='A'||ans[0]=='B'||ans[0]=='C'||ans[0]=='D')) {
                    current["a"] = string(1, ans[0]); // just store the letter
                } else {
                    string letter = "?";
                    for(const auto &opt : current["options"]) {
                        string optStr = opt.get<string>();
                        size_t closeParen = optStr.find(')');
                        if(closeParen != string::npos) {
                            string optText = optStr.substr(closeParen + 1);
                            while(!optText.empty() && isspace(optText[0])) optText.erase(0,1);
                            if(optText == ans) {
                                letter = string(1, optStr[0]);
                                break;
                            }
                        }
                    }
                    current["a"] = letter; 
                }
                continue;
            }
        }

        if(!current.empty()) out.push_back(current);

        {
            lock_guard<mutex> lock(cache_mtx);
            CacheEntry new_entry;
            new_entry.questions = out;
            new_entry.timestamp = std::chrono::steady_clock::now();
            quiz_cache[genre] = new_entry;
        }

        {
            lock_guard<mutex> final_gen_lock(generation_mtx);
            generation_cvs.erase(genre);
        }
        cv->notify_all();

        return {out,false};
    } 
}

void remove_client(int sock) {
    lock_guard<mutex> lk(clients_mutex);
    auto it = clients_by_sock.find(sock);
    if(it != clients_by_sock.end()) {
        try { close(it->first); } catch(...) {}
        cout << "Removed client sock=" << it->first
                  << " roll=" << it->second->rollno
                  << " score=" << it->second->score.load() << "\n";
        clients_by_sock.erase(it);
    }
}

void client_receive_loop(shared_ptr<ClientInfo> ci) {
    int sock = ci->sock;
    char buf[4096];
    while (ci->active.load()) {
        ssize_t n = recv(sock, buf, sizeof(buf), 0);
        if(n <= 0) {
            ci->active = false;
            break;
        }
        ci->recv_buffer.append(buf, buf + n);
        json obj;
        while (recv_json_from_buf(ci->recv_buffer, obj)) {
            string type = obj.value("type", "");
            if(type == "ALIVE_OK") {
                cout<<"sent a ok message to server\n";
                ci->last_alive = chrono::steady_clock::now();
            } else if(type == "ANSWER") {
                int qid = obj.value("qid", -1);
                string name = obj.value("client", "");
                string ans = obj.value("answer", "");
                if(qid >= 0 && qid < (int)ci->questions.size()) {
                    string correct = ci->questions[qid].value("a", "");
                    cout<<"received the answr as "<<ans<<"from the client "<< name<<"\n";
                    if(!ans.empty() && toupper(ans[0]) == toupper(correct[0])) {
                        ci->score++;
                    }
                    json resp;
                    resp["type"] = "SCORE_UPDATE";
                    resp["score"] = ci->score.load();
                    resp["correct"]=correct;
                    send_json(sock, resp);
                } else {
                    json resp; resp["type"]="INFO"; resp["msg"]="Invalid qid";
                    send_json(sock, resp);
                }
            } else if(type == "ANSWER_AND_LEADERBOARD_REQUEST") {

                int qid = obj.value("qid", -1);
                string ans = obj.value("answer", "");
                json resp;
                if(qid >= 0 && qid < (int)ci->questions.size()) {
                    string correct = ci->questions[qid].value("a", "");
                    
                    if(!ans.empty() && toupper(ans[0]) == toupper(correct[0])) {
                        ci->score++;
                    }
                    
                    resp["score"] = ci->score.load();
                    resp["correct"]=correct;
                } else {
                    json resp; resp["type"]="INFO"; resp["msg"]="Invalid qid";
                    send_json(sock, resp);
                }
                json board = json::array();
                {
                    lock_guard<mutex> lk(clients_mutex);
                    for(auto &p : clients_by_sock) {
                        auto c = p.second;
                        json e;
                        e["rollno"] = c->rollno;
                        e["name"] = c->name;
                        e["score"] = c->score.load();
                        board.push_back(e);
                    }
                }
                resp["type"] = "LEADERBOARD_AND_SCORE_UPDATE";
                resp["board"] = board;
                send_json(sock, resp);
            }
             else if(type == "LEADERBOARD_REQUEST") {
                json board = json::array();
                {
                    lock_guard<mutex> lk(clients_mutex);
                    for(auto &p : clients_by_sock) {
                        auto c = p.second;
                        json e;
                        e["rollno"] = c->rollno;
                        e["name"] = c->name;
                        e["score"] = c->score.load();
                        board.push_back(e);
                    }
                }
                json resp;
                resp["type"] = "LEADERBOARD";
                resp["board"] = board;
                send_json(sock, resp);
            } else {
            }
        }
    }
    remove_client(sock);
}

void keep_alive_monitor(shared_ptr<ClientInfo> ci) {
      try {
        while (ci->active) {
            if (!send_json(ci->sock, {{"type", "KEEP_ALIVE"}})) {
                ci->active = false;
                break;
            }

            auto start = chrono::steady_clock::now();

            while (ci->active && 
                   std::chrono::steady_clock::now() - start < std::chrono::seconds(KEEP_ALIVE_INTERVAL)) {
                std::this_thread::sleep_for(5s);
                if (std::chrono::steady_clock::now() - ci->last_alive < std::chrono::seconds(KEEP_ALIVE_INTERVAL)) {
                    break;
                }
            }

            if (std::chrono::steady_clock::now() - ci->last_alive >= std::chrono::seconds(KEEP_ALIVE_INTERVAL)) {
                ci->active = false;
                break;
            }
        }
    } catch (...) {
        ci->active = false;
    }

    remove_client(ci->sock);
}

void handle_client_conn(int sock, struct sockaddr_in addr) {
    string buffer;
    char tmp[2048];
    while (true) {
        ssize_t n = recv(sock, tmp, sizeof(tmp), 0);
        if(n <= 0) { close(sock); return; }
        buffer.append(tmp, tmp + n);
        json obj;
        if(recv_json_from_buf(buffer, obj)) {
            if(obj.value("type","") != "CONNECT") {
                json r; r["type"]="INFO"; r["msg"]="Send CONNECT first";
                send_json(sock, r);
                close(sock); return;
            }
            string roll = obj.value("rollno", "");
            string name = obj.value("name", "");
            string genre = obj.value("genre", "general");
            shared_ptr<ClientInfo> ci = make_shared<ClientInfo>();
            ci->sock = sock;
            ci->rollno = roll;
            ci->name = name;
            ci->genre = genre;
            ci->score = 0;
            ci->active = true;
            ci->last_alive = chrono::steady_clock::now();
            ci->recv_buffer = buffer; 
            ci->from_cache=false;

            {
                lock_guard<mutex> lk(clients_mutex);
                if ((int)clients_by_sock.size() >= MAX_CLIENTS) {
                    json r; r["type"]="INFO"; r["msg"]="Server full";
                    send_json(sock, r);
                    close(sock);
                    return;
                }
                clients_by_sock[sock] = ci;
            }
            cout << "Client registered from " << inet_ntoa(addr.sin_addr) << ":" << ntohs(addr.sin_port)
                      << " roll=" << roll << " genre=" << genre << "\n";

            auto questions_info=fetch_questions_from_llm(ci->genre,ci->sock);

            if((questions_info.questions).empty()) {
                json r; r["type"]="INFO"; r["msg"]="Failed to fetch questions from LLM";
                send_json(sock, r);
                remove_client(sock);
                return;
            }
            ci->questions = questions_info.questions;
            ci->from_cache=questions_info.from_cache;
            json connected;
            connected["type"]="INFO"; 
            if(questions_info.from_cache)
            connected["msg"]="Connected to server, questions fetched from cache";
            else
            connected["msg"]="Connected to server, questions fetched from llm";
            send_json(sock, connected);
            // start receive thread - doing this afer receivingg the qns from llm
            // so that we dont have to put extra condn in waiting
            thread keep_alive_thr(keep_alive_monitor, ci);
            keep_alive_thr.detach();
            thread recv_thr(client_receive_loop, ci);
            recv_thr.detach();

            // allow questions, while client active and within quiz duration
            auto quiz_start = chrono::steady_clock::now();
            for(size_t qid = 0; qid < ci->questions.size(); ++qid) {
                if(!ci->active) break;
                auto elapsed = std::chrono::steady_clock::now() - quiz_start;
                if(elapsed > std::chrono::seconds(QUIZ_DURATION_SECONDS)) break;

                json qmsg;
                qmsg["type"] = "QUESTION";
                qmsg["qid"] = (int)qid;
                qmsg["q"] = ci->questions[qid].value("q", "");
                qmsg["options"] = ci->questions[qid].value("options", json::array());
                qmsg["time_allowed"] = 30;
                if(!send_json(sock, qmsg)) {
                    ci->active = false;
                    break;
                }
                for(int i=0;i<11;i++){
                    if(!ci->active) break;
                    this_thread::sleep_for(1s);
                }
            }

            json endm; endm["type"]="END"; endm["msg"]="Quiz over - final scores available";
            endm["score"]=(int)ci->score;
            send_json(sock, endm);
            ci->active = false;
            this_thread::sleep_for(1s);
            remove_client(sock);
            return;
        }
    }
}

int main() {
    int port = 12052;
     cout << "Server will listen on port " << port << "\n";

    curl_global_init(CURL_GLOBAL_DEFAULT);

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if(server_fd == -1) { perror("socket"); return 1; }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY; 
    addr.sin_port = htons(port);

    if(bind(server_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) { perror("bind"); return 1; }
    if(listen(server_fd, MAX_CLIENTS) < 0) { perror("listen"); return 1; }

     cout << "Quiz server listening on 0.0.0.0:" << port << " (max clients " << MAX_CLIENTS << ")\n";
    // reserving the llm slot with my roll ee11052
    string rollno="ee22btech11052";
    if (!reserveLLM(rollno)) {
         cerr << "Could not reserve LLM slot. Exiting.\n";
        return 1;
    }

     cout << "Reservation successful. Starting quiz server...\n";

    // auto questions = fetch_questions_from_llm("ee22btech11052", "science");
    // cout<<"after fetching qns, thw no of questions fetched is "<<questions.size()<<"\n";

    bool timer_started=false;
    while (true) {
        sockaddr_in client_addr;
        socklen_t len = sizeof(client_addr);
        int client_sock = accept(server_fd, (struct sockaddr*)&client_addr, &len);
        if(client_sock < 0) { perror("accept"); continue; }
        {
            lock_guard<mutex> lk(clients_mutex);
            if((int)clients_by_sock.size() >= MAX_CLIENTS) {
                json r; r["type"]="INFO"; r["msg"]="Server full";
                send_json(client_sock, r);
                close(client_sock);
                continue;
            }
        }
       
        thread handler(handle_client_conn, client_sock, client_addr);
        handler.detach();
    }

    curl_global_cleanup();
    close(server_fd);
    return 0;
}
