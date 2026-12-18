<?php
// Copy this file to config.php next to it and fill it in. config.php is never sent to visitors.
return [
    // The MySQL database made in the hosting panel (Databases).
    'db_host' => 'localhost',
    'db_name' => '',
    'db_user' => '',
    'db_pass' => '',
    // The password of the admin page (/tc/admin/). Long and not used anywhere else.
    'admin_password' => '',
    // A Discord webhook: a message for every new upload. Empty: none.
    'discord_webhook' => '',
    // Uploads one GD account may make in a day, and the largest one in bytes.
    'uploads_per_day' => 10,
    'max_upload_bytes' => 3000000,
];
