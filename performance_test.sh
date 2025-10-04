#!/bin/bash


SERVER_IP="192.168.50.111" 
SERVER_PORT="12052"
CLIENT_COUNTS=(1)
RESULTS_FILE="temp.csv"

# --- Check for custom IP/Port from command line ---
if [ "$#" -eq 2 ]; then
    SERVER_IP=$1
    SERVER_PORT=$2
    echo "Using custom server address: ${SERVER_IP}:${SERVER_PORT}"
fi

# --- Step 1: Compile the performance bot client ---
echo "Compiling performance_bot.cpp..."
g++ -std=c++17 -pthread performance_bot.cpp -o performance_bot
if [ $? -ne 0 ]; then
    echo "Compilation failed."
    exit 1
fi
echo "Compilation successful."

# --- Step 2: Prepare the results file ---
echo "Preparing results file: ${RESULTS_FILE}"
# Create the CSV header
# echo "ConcurrentClients,ClientName,QuestionLatency(ms),AvgAnswerLatency(ms),Throughput(Bytes/s)" > ${RESULTS_FILE}

# --- Step 3: Run the tests for each client count ---
for count in "${CLIENT_COUNTS[@]}"; do
    echo ""
    echo "----------------------------------------------------"
    echo "Starting test with ${count} concurrent client(s)..."
    echo "----------------------------------------------------"

    pids=()
    temp_files=()

    for i in $(seq 1 $count); do
        NAME="Bot_${count}_${i}" # e.g., Bot_4_1
        ROLL="perf_test_${count}_${i}"
        TEMP_FILE="output_${NAME}.tmp"
        
        # --- FIX ---
        # Instead of trying to capture output in a variable (which causes a race condition),
        # we redirect the background process's output directly to a temporary file.
        ./performance_bot "$SERVER_IP" "$SERVER_PORT" "$ROLL" "$NAME" "science" > "$TEMP_FILE" 2>&1 &
        
        pids+=($!) # Store the PID of the last backgrounded process
        temp_files+=($TEMP_FILE) # Store the name of the temp file
    done

    # Wait for all bots in the current batch to finish
    echo "Waiting for ${count} bot(s) to complete..."
    for pid in "${pids[@]}"; do
        wait $pid
    done
    
    # Once all bots are done, collect their results from the temp files
    echo "Collecting results..."
    # for file in "${temp_files[@]}"; do
    #     output_data=$(cat "$file")
    #     # Ensure the output is not empty before adding to results
    #     if [ -n "$output_data" ]; then
    #         echo "${count},${output_data}" >> ${RESULTS_FILE}
    #     fi
    #     rm "$file" # Clean up the temp file
    # done
    
    echo "Test with ${count} client(s) completed."
    # Optional: a small delay to ensure the server is ready for the next batch
    sleep 2 
done

echo ""
echo "All performance tests are complete."
echo "Results have been saved to ${RESULTS_FILE}"

