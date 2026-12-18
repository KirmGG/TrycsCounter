<?php
// The admin page: accept, reject, pin and delete uploaded counts.
require __DIR__ . '/../lib.php';

session_set_cookie_params(['path' => dirname($_SERVER['SCRIPT_NAME']), 'secure' => true, 'httponly' => true, 'samesite' => 'Strict']);
session_name('tc_admin');
session_start();
header('Cache-Control: no-store');
header("Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'");

$config = tc_config();
$h = fn($text) => htmlspecialchars((string)$text, ENT_QUOTES, 'UTF-8');

if (isset($_POST['password'])) {
    if ($config['admin_password'] !== '' && hash_equals($config['admin_password'], (string)$_POST['password'])) {
        session_regenerate_id(true);
        $_SESSION['admin'] = true;
        $_SESSION['csrf'] = bin2hex(random_bytes(16));
    } else {
        sleep(2);
    }
    header('Location: ./');
    exit;
}

$admin = !empty($_SESSION['admin']);
if ($admin && isset($_POST['action'], $_POST['id']) && hash_equals($_SESSION['csrf'], (string)($_POST['csrf'] ?? ''))) {
    $id = (int)$_POST['id'];
    $db = tc_db();
    switch ($_POST['action']) {
        case 'accept': $db->prepare("UPDATE counts SET status = 'accepted' WHERE id = ?")->execute([$id]); break;
        case 'reject': $db->prepare("UPDATE counts SET status = 'rejected', pinned = 0 WHERE id = ?")->execute([$id]); break;
        case 'pin': $db->prepare('UPDATE counts SET pinned = 1 - pinned WHERE id = ?')->execute([$id]); break;
        case 'delete': $db->prepare('DELETE FROM counts WHERE id = ?')->execute([$id]); break;
    }
    header('Location: ./' . (isset($_GET['all']) ? '?all' : ''));
    exit;
}
if ($admin && isset($_GET['logout'])) {
    session_destroy();
    header('Location: ./');
    exit;
}
// The data of any count, also one not accepted yet.
if ($admin && isset($_GET['download'])) {
    $query = tc_db()->prepare('SELECT level_name, data FROM counts WHERE id = ?');
    $query->execute([(int)$_GET['download']]);
    $row = $query->fetch();
    if (!$row) exit('Not found');
    header('Content-Type: application/json');
    header('Content-Disposition: attachment; filename="count-' . (int)$_GET['download'] . '.tfwc"');
    echo gzuncompress($row['data']);
    exit;
}
?>
<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>TrycsCounter database</title>
<style>
    body { font: 14px system-ui, sans-serif; background: #16181d; color: #e6e6e6; margin: 0; padding: 24px; }
    h1 { font-size: 20px; margin: 0 0 16px; }
    a { color: #7cc4ff; }
    table { border-collapse: collapse; width: 100%; }
    th, td { text-align: left; padding: 8px 10px; border-bottom: 1px solid #2c3038; vertical-align: middle; }
    th { color: #9aa3ad; font-weight: 600; }
    form { display: inline; }
    button { background: #2c3038; color: #e6e6e6; border: 0; border-radius: 6px; padding: 5px 10px; cursor: pointer; }
    button.ok { background: #2f7d45; }
    button.bad { background: #8a3030; }
    input { padding: 6px 8px; border-radius: 6px; border: 1px solid #2c3038; background: #0f1115; color: #e6e6e6; }
    .pending { color: #f0b44c; } .accepted { color: #6fd38a; } .rejected { color: #e57373; }
    .bar { display: flex; gap: 16px; align-items: center; margin-bottom: 16px; }
</style>
</head>
<body>
<?php if (!$admin): ?>
<h1>TrycsCounter database</h1>
<form method="post"><input type="password" name="password" placeholder="Password" autofocus> <button>Sign in</button></form>
<?php else:
    $all = isset($_GET['all']);
    // Counts uploaded before the click mode was stored.
    foreach (tc_db()->query("SELECT id, data FROM counts WHERE click_mode = ''")->fetchAll() as $old) {
        $run = json_decode(gzuncompress($old['data']), true);
        tc_db()->prepare('UPDATE counts SET click_mode = ? WHERE id = ?')->execute([tc_click_mode($run['events'] ?? []), $old['id']]);
    }
    $rows = tc_db()->query('SELECT id, server, level_id, level_name, run_name, username, confirmed, status, pinned, clicks, click_mode, hardest, summary, mod_version,
        gd_version, created, size FROM counts ' . ($all ? '' : "WHERE status = 'pending' ") . 'ORDER BY created DESC LIMIT 300')->fetchAll();
    $button = function (array $row, string $action, string $label, string $class = '') use ($h, $all) {
        return '<form method="post"' . ($all ? ' action="?all"' : '') . '><input type="hidden" name="csrf" value="' . $h($_SESSION['csrf'])
            . '"><input type="hidden" name="id" value="' . (int)$row['id'] . '"><button name="action" value="' . $action . '" class="'
            . $class . '"' . ($action === 'delete' ? ' onclick="return confirm(\'Delete this count?\')"' : '') . '>' . $label . '</button></form>';
    };
?>
<div class="bar">
    <h1>TrycsCounter database</h1>
    <a href="./"<?= $all ? '' : ' style="font-weight:700"' ?>>Waiting</a>
    <a href="?all"<?= $all ? ' style="font-weight:700"' : '' ?>>All</a>
    <a href="?logout">Sign out</a>
</div>
<?php if (!$rows): ?><p>Nothing here.</p><?php else: ?>
<table>
<tr><th>#</th><th>Level</th><th>Name</th><th>Author</th><th>Clicks</th><th>Hardest</th><th>Summary</th><th>Mod / GD</th><th>Uploaded</th><th>Status</th><th></th></tr>
<?php foreach ($rows as $row): ?>
<tr>
    <td><?= (int)$row['id'] ?></td>
    <td><?= $h($row['level_name']) ?> <small>(<?= (int)$row['level_id'] ?>)</small><?= $row['server'] !== ''
        ? '<br><small class="pending">GDPS ' . $h($row['server']) . '</small>' : '' ?></td>
    <td><?= $h($row['run_name']) ?></td>
    <td><?= $h($row['username']) ?><?= $row['confirmed'] ? '' : ' <small class="pending">(not confirmed)</small>' ?></td>
    <td><?= (int)$row['clicks'] ?><?= $row['click_mode'] !== '' ? ' <small>(' . $h($row['click_mode']) . ')</small>' : '' ?></td>
    <td><?= $h(round((float)$row['hardest'], 2)) ?>f</td>
    <td><?= $h($row['summary']) ?></td>
    <td><?= $h($row['mod_version']) ?> / <?= $h($row['gd_version']) ?></td>
    <td><?= date('Y-m-d H:i', (int)$row['created']) ?></td>
    <td class="<?= $h($row['status']) ?>"><?= $h($row['status']) ?><?= $row['pinned'] ? ', pinned' : '' ?></td>
    <td>
        <a href="?download=<?= (int)$row['id'] ?>">.tfwc</a>
        <?= $row['status'] !== 'accepted' ? $button($row, 'accept', 'Accept', 'ok') : '' ?>
        <?= $row['status'] !== 'rejected' ? $button($row, 'reject', 'Reject', 'bad') : '' ?>
        <?= $row['status'] === 'accepted' ? $button($row, 'pin', $row['pinned'] ? 'Unpin' : 'Pin') : '' ?>
        <?= $button($row, 'delete', 'Delete', 'bad') ?>
    </td>
</tr>
<?php endforeach; ?>
</table>
<?php endif; endif; ?>
</body>
</html>
