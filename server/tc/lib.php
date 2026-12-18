<?php
// The level database of TrycsCounter: counted runs that players upload and the admin accepts.

declare(strict_types=1);

const TC_ARGON_VALIDATE = 'https://argon.globed.dev/v2/token/validate';

function tc_config(): array {
    static $config = null;
    if ($config === null) {
        $path = __DIR__ . '/config.php';
        if (!is_file($path)) tc_fail(500, 'The database is not set up yet');
        $config = require $path;
    }
    return $config;
}

function tc_db(): PDO {
    static $db = null;
    if ($db !== null) return $db;
    $c = tc_config();
    try {
        $db = new PDO("mysql:host={$c['db_host']};dbname={$c['db_name']};charset=utf8mb4", $c['db_user'], $c['db_pass'], [
            PDO::ATTR_ERRMODE => PDO::ERRMODE_EXCEPTION,
            PDO::ATTR_DEFAULT_FETCH_MODE => PDO::FETCH_ASSOC,
        ]);
    } catch (PDOException $e) {
        error_log('TrycsCounter database: ' . $e->getMessage());
        tc_fail(500, 'The database is not reachable');
    }
    $db->exec("CREATE TABLE IF NOT EXISTS counts (
        id INT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
        level_id INT UNSIGNED NOT NULL,
        level_name VARCHAR(64) NOT NULL,
        account_id INT UNSIGNED NOT NULL,
        username VARCHAR(32) NOT NULL,
        status ENUM('pending', 'accepted', 'rejected') NOT NULL DEFAULT 'pending',
        pinned TINYINT(1) NOT NULL DEFAULT 0,
        clicks INT UNSIGNED NOT NULL,
        hardest DOUBLE NOT NULL,
        summary VARCHAR(160) NOT NULL,
        mod_version VARCHAR(24) NOT NULL,
        gd_version VARCHAR(12) NOT NULL,
        created INT UNSIGNED NOT NULL,
        size INT UNSIGNED NOT NULL,
        data MEDIUMBLOB NOT NULL,
        KEY by_level (level_id, status),
        KEY by_account (account_id, created)
    ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
    // Added after the first version of the table.
    $db->exec("ALTER TABLE counts ADD COLUMN IF NOT EXISTS run_name VARCHAR(64) NOT NULL DEFAULT '' AFTER level_name,
        ADD COLUMN IF NOT EXISTS click_mode VARCHAR(8) NOT NULL DEFAULT '' AFTER clicks,
        ADD COLUMN IF NOT EXISTS server VARCHAR(128) NOT NULL DEFAULT '' AFTER id,
        ADD COLUMN IF NOT EXISTS confirmed TINYINT(1) NOT NULL DEFAULT 1 AFTER username,
        ADD COLUMN IF NOT EXISTS ip_hash CHAR(16) NOT NULL DEFAULT '' AFTER confirmed,
        ADD INDEX IF NOT EXISTS by_server_level (server, level_id, status),
        ADD INDEX IF NOT EXISTS by_ip (ip_hash, created)");
    return $db;
}

function tc_json(array $data, int $code = 200): never {
    http_response_code($code);
    header('Content-Type: application/json; charset=utf-8');
    header('Cache-Control: no-store');
    echo json_encode($data, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
    exit;
}

function tc_fail(int $code, string $error): never {
    tc_json(['error' => $error], $code);
}

// The GD account of an Argon token, checked by the Argon server: ['account_id', 'user_id', 'username'] or null.
function tc_argon_account(string $token): ?array {
    if ($token === '' || strlen($token) > 1024) return null;
    $curl = curl_init(TC_ARGON_VALIDATE);
    curl_setopt_array($curl, [
        CURLOPT_POST => true,
        CURLOPT_POSTFIELDS => json_encode(['token' => $token]),
        CURLOPT_HTTPHEADER => ['Content-Type: application/json'],
        CURLOPT_RETURNTRANSFER => true,
        CURLOPT_TIMEOUT => 10,
    ]);
    $body = curl_exec($curl);
    $code = curl_getinfo($curl, CURLINFO_RESPONSE_CODE);
    curl_close($curl);
    if ($body === false || $code !== 200) {
        error_log("TrycsCounter: Argon answered HTTP $code");
        tc_fail(502, 'Could not check your GD account, try again later');
    }
    $reply = json_decode($body, true);
    if (!is_array($reply) || empty($reply['valid']) || !isset($reply['account_data']['account_id'])) return null;
    return $reply['account_data'];
}

// The GDPS a count is from: its address without "https://" and "www.", as the mod cuts it. '' for the official servers.
function tc_server(mixed $value): string {
    if (!is_string($value)) tc_fail(400, 'Not a server address');
    $url = rtrim(preg_replace('#^(https?://)?(www\.)?#', '', strtolower($value)), '/');
    if (explode('/', $url, 2)[0] === 'boomlings.com') return '';
    if (strlen($url) > 128 || !preg_match('#^[a-z0-9.:/_%~-]*$#', $url)) tc_fail(400, 'Not a server address');
    return $url;
}

// Who uploads, for the daily limit of GDPS uploads, which have no confirmed account. Not the address itself.
function tc_ip_hash(): string {
    return substr(hash_hmac('sha256', $_SERVER['REMOTE_ADDR'] ?? '', tc_config()['db_pass']), 0, 16);
}

function tc_discord(string $text): void {
    $url = tc_config()['discord_webhook'] ?? '';
    if ($url === '') return;
    $curl = curl_init($url);
    curl_setopt_array($curl, [
        CURLOPT_POST => true,
        CURLOPT_POSTFIELDS => json_encode(['content' => $text, 'allowed_mentions' => ['parse' => []]]),
        CURLOPT_HTTPHEADER => ['Content-Type: application/json'],
        CURLOPT_RETURNTRANSFER => true,
        CURLOPT_TIMEOUT => 5,
    ]);
    curl_exec($curl);
    curl_close($curl);
}

// The address of this folder on the site, for links: https://host/tc
function tc_base_url(): string {
    $dir = rtrim(str_replace('\\', '/', dirname($_SERVER['SCRIPT_NAME'], 2)), '/');
    return 'https://' . $_SERVER['HTTP_HOST'] . $dir;
}

// How the clicks were made: Click Between Frames, Click Between Steps or neither (fields 7 and 6 of an input).
function tc_click_mode(array $events): string {
    $steps = false;
    foreach ($events as $event) {
        if (!is_array($event)) continue;
        if (!empty($event[7])) return 'CBF';
        if (!empty($event[6])) $steps = true;
    }
    return $steps ? 'CBS' : 'none';
}

// A count as the mod lists it (without its data).
function tc_listed(array $row): array {
    return [
        'id' => (int)$row['id'],
        'server' => $row['server'],
        'level' => (int)$row['level_id'],
        'levelName' => $row['level_name'],
        'name' => $row['run_name'],
        'author' => $row['username'],
        'accountId' => (int)$row['account_id'],
        'confirmed' => (bool)$row['confirmed'],
        'pinned' => (bool)$row['pinned'],
        'clicks' => (int)$row['clicks'],
        'clickMode' => $row['click_mode'],
        'hardest' => (float)$row['hardest'],
        'summary' => $row['summary'],
        'modVersion' => $row['mod_version'],
        'gd' => $row['gd_version'],
        'created' => (int)$row['created'],
    ];
}
