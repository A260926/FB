cc "${cflags[@]}" -Werror=implicit-function-declaration task_support/api_consumer.c "$app_dir/h261_rtp.o" "${libs[@]}" -o .task-build/api_consumer
.task-build/api_consumer
cc "${cflags[@]}" -Werror=implicit-function-declaration examples/rtp_capture.c "$app_dir/h261_rtp.o" "${libs[@]}" -o .task-build/example
cc task_support/check_packets.c -o .task-build/check_packets
packet_dir=$(mktemp -d .task-build/packets.XXXXXX)
trap 'rm -rf "$packet_dir"' EXIT
.task-build/example "$packet_dir/output.rtp"
.task-build/check_packets "$packet_dir/output.rtp"
