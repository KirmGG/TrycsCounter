<?php
// GET ?level=ID[&server=GDPS]: the accepted counts of a level, pinned first, then the newest. No server: the official ones.
require __DIR__ . '/../lib.php';

$level = filter_input(INPUT_GET, 'level', FILTER_VALIDATE_INT, ['options' => ['min_range' => 1]]);
if (!$level) tc_fail(400, 'No level ID');
$server = tc_server($_GET['server'] ?? '');
$query = tc_db()->prepare("SELECT id, server, level_id, level_name, run_name, click_mode, account_id, username, confirmed, pinned, clicks, hardest,
    summary, mod_version, gd_version, created FROM counts WHERE server = ? AND level_id = ? AND status = 'accepted'
    ORDER BY pinned DESC, created DESC LIMIT 100");
$query->execute([$server, $level]);
tc_json(['counts' => array_map('tc_listed', $query->fetchAll())]);
