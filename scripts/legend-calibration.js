import { ckmeans, ckmeansBreaks } from "../index.js";

const readings = [0, 2, 10, 13, 1e12, 1e12 + 1, 1e12 + 6, 1e12 + 7];
const within = (part) => {
    const centered = part.map((x) => x - part[0]);
    const mean = centered.reduce((a, b) => a + b, 0) / centered.length;
    return centered.reduce((a, b) => a + (b - mean) ** 2, 0);
};
const groups = ckmeans(readings, 4);
const proposed = [readings.slice(0, 2), readings.slice(2, 4),
    readings.slice(4, 6), readings.slice(6)];
console.log("groups:", JSON.stringify(groups));
console.log("returned spread:", groups.reduce((a, b) => a + within(b), 0));
console.log("spread if split into four pairs:",
    proposed.reduce((a, b) => a + within(b), 0));
console.log("legend thresholds:", JSON.stringify(ckmeansBreaks(readings, 4)));

const replay = Array.from({ length: 640 }, (_, i) => 100 * (i % 4) + i % 9);
const start = process.cpuUsage();
for (let i = 0; i < 40; ++i) ckmeansBreaks(replay, 4);
const cpu = process.cpuUsage(start);
console.log("legend batch CPU (microseconds):", cpu.user + cpu.system);
