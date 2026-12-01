// SPDX-License-Identifier: GPL-2.0
// Cells of the threads in columns, every kind of the threads (P, E, D) in its own columns (never mixed in a column),
// the kinds in the given order, column by column; as few rows as possible so that the columns fit maxColumns
.pragma library

// CPU numbers as a short text with ranges: [16, 17, 18, 19, 22] -> "CPU 16–19, 22"
function cpuList(cpus) {
    const sorted = cpus.slice().sort((a, b) => a - b)
    const parts  = []

    for (let i = 0; i < sorted.length; ++i) {
        let last = i

        while (last + 1 < sorted.length && sorted[last + 1] === sorted[last] + 1)
            ++last

        parts.push(last > i ? sorted[i] + "–" + sorted[last] : String(sorted[i]))
        i = last
    }

    return "CPU " + parts.join(", ")
}

// Topology lines of the tool tip of a thread: ids, threads of the same core (SMT) and of the same cluster (shared L2).
// id(cpu, field): value of core_id / cluster_id / die_id / physical_package_id of a thread, cpuCount: number of threads
function topologyText(cpu, cpuCount, id) {
    const core    = id(cpu, "core")
    const cluster = id(cpu, "cluster")
    const pkg     = id(cpu, "package")
    const lines   = ["Core " + core + " · Cluster " + cluster + " · Die " + id(cpu, "die") + " · Package " + pkg]

    const coreMates    = []
    const clusterMates = []

    for (let other = 0; other < cpuCount; ++other) {
        if (other === cpu || id(other, "package") !== pkg)
            continue

        if (id(other, "core") === core)
            coreMates.push(other)
        else if (cluster !== undefined && id(other, "cluster") === cluster)
            clusterMates.push(other)
    }

    if (coreMates.length > 0)
        lines.push("Same core (SMT): " + cpuList(coreMates))

    if (clusterMates.length > 0)
        lines.push("Same cluster (shared L2 cache): " + cpuList(clusterMates))

    return lines.join("\n")
}

// groups: arrays of the CPU numbers in the order of the kinds;
// result: { rows, columns, positions: { cpu: [row, column] }, groups: [{ index (in groups), column, span, count }] }
function place(groups, maxColumns) {
    const nonEmpty = groups.filter(group => group.length > 0)
    const total    = nonEmpty.reduce((sum, group) => sum + group.length, 0)
    const limit    = Math.max(maxColumns, nonEmpty.length)
    let rows = 1

    while (rows < total && nonEmpty.reduce((sum, group) => sum + Math.ceil(group.length / rows), 0) > limit)
        ++rows

    // One column per kind if it makes the grid at most 25 % higher: no column with a few threads left over
    const longest = nonEmpty.reduce((max, group) => Math.max(max, group.length), 0)

    if (longest > rows && longest <= rows * 1.25 && nonEmpty.length <= limit)
        rows = longest

    const positions = {}
    const placed    = []
    let column = 0

    for (const group of nonEmpty) {
        const span = Math.ceil(group.length / rows)

        for (let i = 0; i < group.length; ++i)
            positions[group[i]] = [i % rows, column + Math.floor(i / rows)]

        placed.push({ index: groups.indexOf(group), column: column, span: span, count: group.length })
        column += span
    }

    return { rows: Math.max(rows, 1), columns: column, positions: positions, groups: placed }
}
