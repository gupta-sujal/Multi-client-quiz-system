Dependencies:
We need to have json.hpp file installed

For compiling the 1-A server and client
g++ -std=c++17 quiz_server.cpp -o quiz_server -pthread -lcurl
g++ -std=c++17 client.cpp -o client -pthread -lcurl

To run it,
./quiz_server
./client 192.168.50.111 12052 ee22btech11052 Sri science



For compiling the 1-B server and client
g++ -std=c++17 quiz_server-b.cpp -o quiz_server-b -pthread -lcurl
g++ -std=c++17 client.cpp -o client -pthread -lcurl

To run them,
./quiz_server-b
./client 192.168.50.111 12052 ee22btech11052 Sri science

The code used to measure latency and throughputs has been attched as performance_bot.cpp and the bash script is performance_test.sh which can be run by ./performance_test and the number of clients need to be changed in the script 
Sample output:

[INFO] Connected to server, questions fetched from llm

QUESTION #1
 Which scientist is known as the "Father of Modern Chemistry"?
A) Albert Einstein
B) Isaac Newton
C) Antoine Lavoisier
D) Galileo Galilei
Your answer (A/B/C/D) or type /leaderboard (10s to answer): c
[INFO] Time's up on 1! Automatically sending Z as answer.

correct ans is ->C.
[SCORE] Your score: 0


QUESTION #2
 What is the smallest unit of life called?
A) Atom
B) Cell
C) Gene
D) Molecule
Your answer (A/B/C/D) or type /leaderboard (10s to answer): 
correct ans is ->C.
[SCORE] Your score: 1
a

QUESTION #3
 Which gas makes up the largest percentage of Earth's atmosphere?
A) Oxygen
B) Nitrogen
C) Carbon Dioxide
D) Hydrogen
Your answer (A/B/C/D) or type /leaderboard (10s to answer): 
correct ans is ->B.
[SCORE] Your score: 1

QUESTION #4
 Who discovered the law of universal gravitation?
A) Galileo Galilei
B) Isaac Newton
C) Albert Einstein
D) Stephen Hawking
Your answer (A/B/C/D) or type /leaderboard (10s to answer): c

correct ans is ->B.
[SCORE] Your score: 1

QUESTION #5
 Which element is a noble gas and is represented by the symbol He on the periodic table?
A) Helium
B) Hydrogen
C) Iron
D) Oxygen
Your answer (A/B/C/D) or type /leaderboard (10s to answer): a /leaderboard

correct ans is ->A.
[SCORE] Your score: 2
Leaderboard:
ee22btech11052 Sri -> 2
ee22btech11052 Adi -> 2

QUESTION #6
 What is the process called when water turns into water vapor due to heat?
A) Condensation
B) Evaporation
C) Freezing
D) Boiling
Your answer (A/B/C/D) or type /leaderboard (10s to answer): 
[INFO] Time's up on 6! Automatically sending Z as answer.

correct ans is ->D.
[SCORE] Your score: 2

QUESTION #7
 Which scientist developed the theory of relativity?
A) Galileo Galilei
B) Isaac Newton
C) Albert Einstein
D) Stephen Hawking
Your answer (A/B/C/D) or type /leaderboard (10s to answer): c

correct ans is ->C.
[SCORE] Your score: 3

QUESTION #8
 What is the largest planet in our solar system?
A) Mercury
B) Venus
C) Mars
D) Jupiter
Your answer (A/B/C/D) or type /leaderboard (10s to answer): 
[INFO] Time's up on 8! Automatically sending Z as answer.

correct ans is ->D.
[SCORE] Your score: 3

QUESTION #9
 Which gas is responsible for the ozone layer in Earth's stratosphere?
A) Carbon Dioxide
B) Nitrous Oxide
C) Ozone
D) Chlorofluorocarbons (CFCs)
Your answer (A/B/C/D) or type /leaderboard (10s to answer): 

correct ans is ->C.
[SCORE] Your score: 3

QUESTION #10
 Which element is a metal and is represented by the symbol Fe on the periodic table?
A) Hydrogen
B) Iron
C) Gold
D) Sodium
Your answer (A/B/C/D) or type /leaderboard (10s to answer): b

correct ans is ->B.
[SCORE] Your score: 4
Quiz over - final scores available
Your final score is --> 4

----------------------------------------------------------------------

the curl commands used for reserving and calling the LLM api are:

curl -X POST http://192.168.50.142:25000/reserve \
    -H "Content-Type: application/json" \
    -d '{"rollno": "ee22btech11052"}'

curl -X POST http://192.168.50.142:25000/generate_quiz \    -H "Content-Type: application/json" \     -d '{        "rollno": "ee22btech11052",        "messages": [            {                "role": "system",                "content": "You are a trivia generator. Given a genre, output exactly 10 multiple-choice questions. Each question must have 4 options (A, B, C, D) and one correct answer. Return ONLY valid JSON in the following format: {\"questions\":[{\"q\":\"...\",\"options\":[\"A) ...\",\"B) ...\",\"C) ...\",\"D) ...\"],\"a\":\"A\"}, ...]}"
            },
            {
                "role": "user",
                "content": "Generate 10 MCQ trivia questions about science."
            }
        ],
        "temperature": 0.0,
        "max_tokens": 1200
    }'
