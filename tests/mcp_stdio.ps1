param([string]$Executable = 'build/debug/virtualSandbox.exe')

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    $requests = @(
        '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2024-11-05","capabilities":{},"clientInfo":{"name":"stdio-test","version":"1"}}}'
        '{"jsonrpc":"2.0","method":"notifications/initialized"}'
        '{"jsonrpc":"2.0","id":2,"method":"tools/list"}'
        '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"load_experiment","arguments":{"path":"experiments/gltf_viewer/experiment.toml"}}}'
        '{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"get_state"}}'
        '{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"set_camera","arguments":{"pos":[0,2,5],"target":[0,0,0],"fov":55,"mode":"orbit"}}}'
        '{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"set_params","arguments":{"pass":"draw_mesh","values":{"roughness":0.75,"light_dir":[0.25,1,0.5]}}}}'
        '{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"step_and_capture","arguments":{"frames":3,"out":"build/m4_mcp.png"}}}'
        '{"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"get_gpu_timings"}}'
        '{"jsonrpc":"2.0","id":9,"method":"ping"}'
        '{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"load_experiment","arguments":{"path":"experiments/neural_sdf_train/experiment.toml"}}}'
        '{"jsonrpc":"2.0","id":11,"method":"tools/call","params":{"name":"get_neural_metrics"}}'
    )
    $settings = [Diagnostics.ProcessStartInfo]::new()
    $settings.FileName = (Resolve-Path -LiteralPath $Executable).Path
    $settings.Arguments = '--mcp --headless'
    $settings.WorkingDirectory = $root
    $settings.UseShellExecute = $false
    $settings.RedirectStandardInput = $true
    $settings.RedirectStandardOutput = $true
    $settings.RedirectStandardError = $true
    if (!$env:VULKAN_SDK -and $IsWindows) {
        $sdk = [Environment]::GetEnvironmentVariable('VULKAN_SDK', 'Machine')
        if ($sdk) { $settings.Environment['VULKAN_SDK'] = $sdk }
    }

    $process = [Diagnostics.Process]::Start($settings)
    try {
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        foreach ($request in $requests) { $process.StandardInput.WriteLine($request) }
        $process.StandardInput.Close()
        if (!$process.WaitForExit(30000)) {
            $process.Kill()
            throw 'MCP did not shut down after EOF'
        }
        $outText = $stdout.GetAwaiter().GetResult()
        $errText = $stderr.GetAwaiter().GetResult()
        Set-Content -LiteralPath build/m4_mcp.stdout.jsonl -Value $outText -NoNewline -Encoding utf8
        if ($process.ExitCode -ne 0) { throw "MCP exited with $($process.ExitCode): $errText`n$outText" }
    } finally {
        $process.Dispose()
    }

    $replies = @{}
    foreach ($line in ($outText.TrimEnd([char[]]@([char]13,[char]10)) -split '\r?\n')) {
        $reply = ConvertFrom-Json -InputObject $line -AsHashtable
        if ($reply.jsonrpc -ne '2.0' -or !$reply.Contains('id') -or !$reply.Contains('result') -or
            $replies.ContainsKey([int]$reply.id)) { throw "Invalid or unexpected JSON-RPC reply: $line" }
        $replies[[int]$reply.id] = $reply.result
    }
    if ($replies.Count -ne 11 -or $replies[1].protocolVersion -ne '2024-11-05' -or
        $replies[1].serverInfo.name -ne 'virtualSandbox' -or $replies[1].serverInfo.version -ne '0.4.0' -or
        $replies[9].Count -ne 0) { throw 'Invalid handshake, notification handling or ping' }

    $metrics = ConvertFrom-Json $replies[11].content[0].text -AsHashtable
    foreach ($key in 'step','loss','grad_norm','min','max','nan_count','inf_count','nan_inf_count',
                      'total_loss','data_loss','eikonal_loss','mean_grad_norm','mean_eikonal_err','has_nan_inf') {
        if (!$metrics.ContainsKey($key)) { throw "Missing neural metric $key" }
    }
    if ($metrics.has_nan_inf -isnot [bool] -or $metrics.has_nan_inf -or $metrics.loss -ne $metrics.total_loss) {
        throw 'Invalid neural metrics'
    }
    $expected = 'cancel_job,get_gpu_timings,get_job,get_neural_metrics,get_render_graph,get_session_metrics,get_state,load_experiment,reload_experiment,scene_command,set_camera,set_params,set_session_context,start_render_job,step_and_capture'
    $actual = (@($replies[2].tools.name) | Sort-Object) -join ','
    if ($actual -ne $expected) { throw "Unexpected tools: $actual" }
    $results = @{}
    foreach ($id in 3..8) {
        $result = $replies[$id]
        if ($result.isError -or $result.content.Count -ne 1 -or $result.content[0].type -ne 'text') {
            throw "Tool call $id failed: $($result.content[0].text)"
        }
        $results[$id] = ConvertFrom-Json $result.content[0].text -AsHashtable
    }

    if ($results[3].status -ne 'ok' -or $results[3].shader_errors.Count -or $results[4].experiment -ne 'gltf_viewer' -or
        $results[4].frame -ne 1 -or $results[4].passes[0].params.name -notcontains 'roughness') {
        throw 'Experiment did not load with its reflected parameters'
    }
    if (($results[5].pos -join ',') -ne '0,2,5' -or $results[5].fov -ne 55 -or
        ($results[6].applied -join ',') -ne 'light_dir,roughness' -or $results[6].invalid.Count) {
        throw 'Camera or reflected parameter update failed'
    }
    $capture = $results[7]
    $timings = $results[8]
    if ($capture.status -ne 'ok' -or $capture.frame -ne 4 -or $capture.out -ne 'build/m4_mcp.png' -or
        $capture.validation_errors.Count -or $timings.validation_errors.Count -or $timings.samples -ne 4 -or
        $timings.last.total -le 0 -or $timings.last.passes[0].name -ne 'draw_mesh' -or
        $timings.last.passes[0].ms -le 0 -or $timings.avg_30.total -le 0 -or
        $timings.last.total -ne $capture.gpu_ms.total) { throw 'Invalid capture or GPU timings' }
    $png = Get-Item -LiteralPath build/m4_mcp.png
    $bytes = [IO.File]::ReadAllBytes($png.FullName)
    if ($bytes.Length -le 8 -or [BitConverter]::ToString($bytes, 0, 8) -ne '89-50-4E-47-0D-0A-1A-0A') {
        throw 'Invalid PNG capture'
    }
    [ordered]@{
        exit_code = 0
        jsonrpc_lines = $replies.Count
        tools = $replies[2].tools.Count
        frame = $capture.frame
        png_bytes = $png.Length
        gpu = $timings
    } | ConvertTo-Json -Depth 8 -Compress
} finally {
    Pop-Location
}
