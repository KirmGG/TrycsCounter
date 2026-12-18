<?php
// POST JSON {token, level, levelName, name, gd, modVersion, summary, hardest, run}: a count waits for the admin.
// From a GDPS: {server, username, accountId} instead of token.
require __DIR__ . '/../lib.php';

if ($_SERVER['REQUEST_METHOD'] !== 'POST') tc_fail(405, 'Use POST');
$config = tc_config();
$body = file_get_contents('php://input', false, null, 0, $config['max_upload_bytes'] + 1);
if ($body === false || strlen($body) > $config['max_upload_bytes']) tc_fail(413, 'The count is too big');
$in = json_decode($body, true);
if (!is_array($in)) tc_fail(400, 'Not JSON');

$level = filter_var($in['level'] ?? null, FILTER_VALIDATE_INT, ['options' => ['min_range' => 1]]);
$run = $in['run'] ?? null;
if (!$level) tc_fail(400, 'Only online levels can be uploaded');
if (!is_array($run) || !is_array($run['events'] ?? null) || !is_array($run['windows'] ?? null) || !$run['events'])
    tc_fail(400, 'This is not a counted run');

$text = fn($value, int $length) => mb_substr(trim((string)$value), 0, $length);
$server = tc_server($in['server'] ?? '');
$ip = tc_ip_hash();
$db = tc_db();
if ($server === '') {
    $account = tc_argon_account((string)($in['token'] ?? ''));
    if (!$account) tc_fail(401, 'Your GD account could not be confirmed');
    $query = $db->prepare('SELECT COUNT(*) FROM counts WHERE account_id = ? AND confirmed = 1 AND created > ?');
    $query->execute([$account['account_id'], time() - 86400]);
} else {
    // Argon checks accounts only on the official servers: a GDPS name is taken as sent and shown as not confirmed.
    $account = ['account_id' => max(0, (int)($in['accountId'] ?? 0)), 'username' => $text($in['username'] ?? '', 32)];
    if ($account['username'] === '') tc_fail(400, 'No player name');
    $query = $db->prepare('SELECT COUNT(*) FROM counts WHERE ip_hash = ? AND created > ?');
    $query->execute([$ip, time() - 86400]);
}
if ((int)$query->fetchColumn() >= $config['uploads_per_day']) tc_fail(429, 'Too many uploads today, try again tomorrow');

$clicks = 0;
foreach ($run['events'] as $event) {
    if (is_array($event) && !empty($event[1])) ++$clicks;
}
$data = gzcompress(json_encode($run, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES), 9);
$query = $db->prepare('INSERT INTO counts (server, level_id, level_name, run_name, account_id, username, confirmed, ip_hash, clicks,
    click_mode, hardest, summary, mod_version, gd_version, created, size, data) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)');
$query->execute([$server, $level, $text($in['levelName'] ?? '', 64), $text($in['name'] ?? '', 64), $account['account_id'],
    $text($account['username'] ?? '', 32), $server === '' ? 1 : 0, $ip, $clicks, tc_click_mode($run['events']),
    max(0.0, (float)($in['hardest'] ?? 0)), $text($in['summary'] ?? '', 160), $text($in['modVersion'] ?? '', 24),
    $text($in['gd'] ?? '', 12), time(), strlen($data), $data]);
$id = (int)$db->lastInsertId();

tc_discord(sprintf("New count #%d: **%s** (%d%s) by **%s**%s, %d clicks. Check it: %s/admin/",
    $id, $text($in['levelName'] ?? '', 64), $level, $server === '' ? '' : ' on GDPS ' . $server, $account['username'] ?? '?',
    $server === '' ? '' : ' (not confirmed)', $clicks, tc_base_url()));
tc_json(['id' => $id, 'status' => 'pending']);
