// Unless explicitly stated otherwise all files in this repository are licensed
// under the Apache License 2.0.
// This product includes software developed at Datadog (https://www.datadoghq.com/).
// Copyright 2021 Datadog, Inc.

//go:build !race

package ddsketch

// raceEnabled is false for binaries built without the race detector.
const raceEnabled = false
