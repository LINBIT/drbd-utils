#include <terminal/HelpText.h>
#include <terminal/DisplayId.h>
#include <environment_variables.h>

namespace helptext
{
    // 32 kiB (0x8000) default space for help text
    // Larger help text size will still work, but less efficiently
    const size_t DFLT_HELP_TEXT_SPACE    = 0x8000;

    const char* const RSC_LINE_HELP =
        "  Markers:\n"
        "    Selection marker\n"
        "      (Unicode: filled in square, ASCII: asterisk)\n"
        "    Warning marker\n"
        "      (Unicode: yellow hollow triangle, ASCII: yellow exclamation mark)\n"
        "    Alert marker\n"
        "      (Unicode: red filled-in triangle, ASCII: red exclamation mark)\n"
        "    Role symbol:\n"
        "      Primary (Unicode: filled-in circle, ASCII: plus sign)\n"
        "      Secondary (Unicode: hollow circle, ASCII: minus sign)\n"
        "      Unknown resource role (Question mark)\n"
        "  Resource name\n"
        "  Volume status:\n"
        "    Volume warning/alert marker\n"
        "    Count of volumes with a normal state\n"
        "    Total count of volumes\n"
        "  Connection status:\n"
        "    Connection warning/alert marker\n"
        "    Count of connections with a normal state\n"
        "    Total count of connections\n"
        "  Quorum indicator (Y or N)\n\n";

    const char* const RSC_LIST_HELP_1 =
        "\x1B\x01" "Help - Resource list" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Resource list overview\n"
        "Display columns and symbols\n"
        "Navigation Keys\n"
        "Commands\n"
        "\n"
        "\n"
        "\x1B\x01" "Resource list overview" "\x1B\xFF" "\n"
        "\n"
        "The resource list display show the list of active DRBD resources and a summary of the state of "
        "its volumes and connections.\n"
        "\n"
        "\n"
        "\x1B\x01" "Display columns and symbols" "\x1B\xFF" "\n"
        "\n"
        "The resource list display shows, from left to right, the following columns:\n";

    const char* const RSC_LIST_HELP_2 =
        "\x1B\x05" "ENTER      " "\x1B\xFF" " Show resource details for highlighted resource\n"
        "\x1B\x05" "A          " "\x1B\xFF" " Shows resource actions menu\n"
        "\x1B\x05" "C          " "\x1B\xFF" " Shows connection list\n"
        "\x1B\x05" "R          " "\x1B\xFF" " Shows resource list\n"
        "\x1B\x05" "V          " "\x1B\xFF" " Shows volume list\n"
        "\n"
        "\n"
        "\x1B\x01" "Commands" "\x1B\xFF" "\n"
        "\n"
        "In addition to DRBDmon commands (see Help index -> DRBDmon commands), the following commands are available "
        "within the resource list display. The commands work either on the currently highlighted resource or else "
        "a selection of one or more resources.\n";

    const char* const VLM_LINE_HELP =
        "  Markers:\n"
        "    Selection marker\n"
        "      (Unicode: filled in square, ASCII: asterisk)\n"
        "    Warning marker\n"
        "      (Unicode: yellow hollow triangle, ASCII: yellow exclamation mark)\n"
        "    Alert marker\n"
        "      (Unicode: red filled-in triangle, ASCII: red exclamation mark)\n"
        "    DRBD volume number\n"
        "    Minor number of the block special file associated with the DRBD volume\n"
        "    Disk state of the DRBD volume\n"
        "    Quorum indicator (Y or N)\n"
        "    Resynchronization progress, if a resynchronization is currently in progress\n\n";

    const char* const VLM_LIST_HELP_1 =
        "\x1B\x01" "Help - Volume list" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Volume list overview\n"
        "Display columns and symbols\n"
        "Navigation keys\n"
        "Commands\n"
        "\n"
        "\n"
        "\x1B\x01" "Volume list overview" "\x1B\xFF" "\n"
        "\n"
        "The volume list display shows a list of all active volumes for a resource and a summary of "
        "details about each volume on the local node. Typically, you access this display from the resource "
        "details display.\n"
        "\n"
        "\n"
        "\x1B\x01" "Display columns and symbols" "\x1B\xFF" "\n"
        "\n"
        "The line that shows the resource that the volume list belongs to shows, from "
        "left to right, the following columns:\n";

    const char* const VLM_LIST_HELP_2 =
        "The list of volumes shows, from left to right, the following columns:\n";

    const char* const VLM_LIST_HELP_3 =
        "\x1B\x05" "ENTER      " "\x1B\xFF" " Show volume details for highlighted resource\n"
        "\x1B\x05" "A          " "\x1B\xFF" " Shows volume actions menu.\n"
        "            This key also works in page mode if one or multiple volumes are selected.\n"
        "\x1B\x05" "C          " "\x1B\xFF" " Shows connection list\n"
        "\x1B\x05" "R          " "\x1B\xFF" " Shows resource list\n"
        "\n"
        "\n"
        "\x1B\x01" "Commands" "\x1B\xFF" "\n"
        "\n"
        "In addition to DRBDmon commands (see Help index -> DRBDmon commands), the "
        "following DRBD commands are available within the volume list display. The "
        "commands work either on the currently highlighted volume or else a selection of "
        "one or more volumes.\n";

    const char* const PEER_VLM_LIST_HELP_1 =
        "\x1B\x01" "Help - Peer volume list" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Peer volume list overview\n"
        "Display columns and symbols\n"
        "Navigation keys\n"
        "Commands\n"
        "\n"
        "\n"
        "\x1B\x01" "Peer volume list overview" "\x1B\xFF" "\n"
        "\n"
        "The peer volume list display shows a list of all active volumes for a resource on a peer node "
        "and a summary of details about each volume on the local node. "
        "Typically, you access this display from the connection details display.\n"
        "\n"
        "\n"
        "\x1B\x01" "Display columns and symbols" "\x1B\xFF" "\n\n"
        "The line that shows the resource that the peer volume list belongs to shows, from "
        "left to right, the following columns:\n";

    const char* const PEER_VLM_LIST_HELP_2 =
        "The line that shows the connection that the peer volume list belongs to shows, from "
        "left to right, the following columns:\n";

    const char* const PEER_VLM_LIST_HELP_3 =
        "The list of peer volumes shows, from left to right, the following columns:\n"
        "  Markers:\n"
        "    Selection marker\n"
        "      (Unicode: filled in square, ASCII: asterisk)\n"
        "    Warning/Alert marker\n"
        "      (Unicode: yellow hollow/red filled in triangle, ASCII: yellow/red exclamation mark)\n"
        "  DRBD volume number\n"
        "  Minor number of the block special file associated with the DRBD volume\n"
        "  Disk state of the DRBD volume\n"
        "  Quorum indicator\n"
        "  Resynchronization progress, if a resynchronization is currently in progress\n\n";

    const char* const PEER_VLM_LIST_HELP_4 =
        "\x1B\x05" "ENTER      " "\x1B\xFF" " Show volume details for highlighted resource\n"
        "\x1B\x05" "A          " "\x1B\xFF" " Shows volume actions menu.\n"
        "                This key also works in page mode if you have a currently selected volume.\n"
        "\x1B\x05" "C          " "\x1B\xFF" " Shows connection list\n"
        "\x1B\x05" "R          " "\x1B\xFF" " Shows resource list\n"
        "\n"
        "\n"
        "\x1B\x01" "Commands" "\x1B\xFF" "\n"
        "\n"
        "In addition to DRBDmon commands (see Help index -> DRBDmon commands), the "
        "following DRBD commands are available within the peer volume list display. The "
        "commands work either on the resource or the connection associated with the peer volumes.\n";

    const char* const PEER_VLM_DETAIL_HELP_1 =
        "\x1B\x01" "Help - Peer volume details" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Peer volume details overview\n"
        "Navigation keys\n"
        "Commands\n"
        "\n"
        "\n"
        "\x1B\x01" "Peer volume details overview" "\x1B\xFF" "\n"
        "\n"
        "The peer volume details display shows information about a peer node's volume. "
        "Typically, you access this display from the peer volume list display while in cursor "
        "mode, after pressing ENTER on the currently highlighted peer volume. "
        "The volume information shown is similar to what is shown in the volume list "
        "display but in an unabbreviated way.\n"
        "\n"
        "\n"
        "\x1B\x01" "Navigation Keys" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x05" "A          " "\x1B\xFF" " Shows the peer volume actions menu for the peer volume.\n"
        "            See Help index -> Peer volume actions for more details.\n"
        "\n"
        "\n"
        "\x1B\x01" "Commands" "\x1B\xFF" "\n"
        "\n"
        "In addition to DRBDmon commands (see Help index -> DRBDmon commands), the "
        "following DRBD commands are available within the peer volume details display:\n";

    const char* const PEER_VLM_ACT_HELP_1 =
        "\x1B\x01" "Help - Peer volume actions" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Peer volume actions overview\n"
        "Peer volume actions\n"
        "\n"
        "\n"
        "\x1B\x01" "Peer volume actions overview" "\x1B\xFF" "\n"
        "\n"
        "The peer volume actions display shows a menu of actions that you can choose from to "
        "affect the selected peer volume for a given resource. Typically, you access this "
        "display from the peer volume details display. Actions correspond to various drbdadm "
        "and drbdsetup commands.\n"
        "\n"
        "\n"
        "\x1B\x01" "Peer volume actions" "\x1B\xFF" "\n"
        "\n"
        "The volume actions available are:\n"

        "\x1B\x04" "Pause resynchronization" "\x1B\xFF" "\n"
        "    Pauses an active resynchronization to or from the peer node. Note that this may not stop the "
        "resynchronization process if other nodes are available as data source or data target for the "
        "resynchronization.\n"

        "\x1B\x04" "Resume resynchronization" "\x1B\xFF" "\n"
        "    Resumes a previously paused resynchronization to or from the peer node. This command must be "
        "executed on the same node where the pause-resynchronization command was executed.\n"

        "\x1B\x04" "Verify data" "\x1B\xFF" "\n"
        "    Begins an online verification process, comparing data on the local node's volume with data on "
        "the remote (peer) node's volume\n"

        "\x1B\x04" "Invalidate peer volume" "\x1B\xFF" "\n"
        "    \x1B\x03" "CAUTION:" "\x1B\xFF Invalidates the remote (peer) node's data for the volume, "
        "forcing a resynchronization\n";

    const char* const CON_LIST_HELP_1 =
        "\x1B\x01" "Help - Connection list" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Connection list overview\n"
        "Display columns and symbols\n"
        "Navigation keys\n"
        "Commands\n"
        "\n"
        "\n"
        "\x1B\x01" "Connection list overview" "\x1B\xFF" "\n"
        "\n"
        "The connection list display shows a list of peer node connections for a resource "
        "and a summary of details about each connection. Typically, you access this "
        "display from the resource details display.\n"
        "\n"
        "\n"
        "\x1B\x01" "Display columns and symbols" "\x1B\xFF" "\n"
        "\n"
        "The line that shows the resource that the connection list belongs to shows, from "
        "left to right, the following columns:\n";

    const char* const CON_LIST_HELP_2 =
        "The list of connections shows, from left to right, the following columns:\n";

    const char* const CON_LIST_HELP_3 =
        "\x1B\x05" "ENTER      " "\x1B\xFF" " Show connection details for highlighted connection\n"
        "\x1B\x05" "A          " "\x1B\xFF" " Shows connection actions menu.\n"
        "            This key also works in page mode if you have a currently selected connection.\n"
        "\x1B\x05" "R          " "\x1B\xFF" " Shows resource list\n"
        "\x1B\x05" "V          " "\x1B\xFF" " Shows volume list\n"
        "\n"
        "\n"
        "\x1B\x01" "Commands" "\x1B\xFF" "\n"
        "\n"
        "In addition to DRBDmon commands (see Help index -> DRBDmon commands), the "
        "following DRBD commands are available within the connection list display. The "
        "commands work either on the currently highlighted connection or else a selection of "
        "one or more connections.\n";

    const char* const CON_LINE_HELP =
        "  Markers:\n"
        "    Selection marker\n"
        "      (Unicode: filled in square, ASCII: asterisk)\n"
        "    Warning/Alert marker\n"
        "      (Unicode: yellow hollow/red filled in triangle, ASCII: yellow/red exclamation mark)\n"
        "    Role symbol:\n"
        "      Primary (Unicode: filled in circle, ASCII: plus sign)\n"
        "      Secondary (Unicode: hollow circle, ASCII: minus sign)\n"
        "      Unknown resource role (Question mark)\n"
        "  Peer node name\n"
        "  Volume status:\n"
        "    Volume alert marker\n"
        "    Count of volumes with a normal state\n"
        "    Total count of volumes\n"
        "  Connection status\n"
        "  Quorum indicator (Y or N)\n\n";

    const char* const TASKQ_HELP_1 =
        "\x1B\x01" "Help - Task queue" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Types of task queues\n"
        "Navigation keys\n"
        "\n"
        "\n"
        "\x1B\x01" "Types of task queues" "\x1B\xFF" "\n"
        "\n"
        "The task queue displays show the list of entries of the respective task queue. There are four "
        "task queues:\n"
        "\x1B\x01" "    Active tasks queue (ACTQ)" "\x1B\xFF" "\n"
        "        Shows tasks that are currently running\n"
        "\x1B\x01" "    Pending tasks queue (PNDQ)" "\x1B\xFF" "\n"
        "        Shows tasks that are pending execution. Tasks in this queue move to the active queue automatically "
        "as active tasks complete, or they can be manually moved to the suspended tasks queue instead.\n"
        "\x1B\x01" "    Suspended tasks queue (SSPQ)" "\x1B\xFF" "\n"
        "        Shows tasks that are suspended. Tasks in this queue may be canceled or may be moved to the "
        "pending tasks queue.\n"
        "\x1B\x01" "    Finished tasks queue (FINQ)" "\x1B\xFF" "\n"
        "        Shows tasks that have finished execution. A task automatically moves from the active tasks queue "
        "to the finished tasks queue as the task completes. Note that depending on how DRBDmon is configured, "
        "tasks may be discarded automatically upon completion instead of being moved to the finished tasks queue.\n"
        "\n";

    const char* const TASKQ_HELP_2 =
        "For the pending tasks queue:\n"
        "\x1B\x05" "    S          " "\x1B\xFF" " Moves the task to the suspended tasks queue\n"
        "\x1B\x05" "    BACKSPACE  " "\x1B\xFF" " Same as " "\x1B\x05" "S" "\x1B\xFF" "\n"
        "For the suspended tasks queue:\n"
        "\x1B\x05" "    P          " "\x1B\xFF" " Moves the task to the pending tasks queue\n"
        "\x1B\x05" "    INSERT     " "\x1B\xFF" " Same as " "\x1B\x05" "P" "\x1B\xFF" "\n"
        "For the pending, suspended and finished tasks queue:\n"
        "\x1B\x05" "    DEL        " "\x1B\xFF" " Deletes the task entry\n"
        "For the active tasks queue:\n"
        "\x1B\x05" "    DEL        " "\x1B\xFF" " Terminates the running task\n";

    const char* const TASK_DETAIL_HELP_1 =
        "Help - Task details\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Task details overview\n"
        "\n"
        "\n"
        "\x1B\x01" "Task details overview" "\x1B\xFF" "\n"
        "\n"
        "The task details display shows information about a task entry on one of the task queues.\n"
        "\n"
        "The information provided includes the command line being executed, and, depending on the task's state, "
        "may include the ID of the operating system process running the task, the exit code of a completed task "
        "and the data that a task has written to the standard output and/or standard error streams. The amount "
        "of process output that is saved for reviewing in DRBDmon is limited, therefore, the output data that is "
        "shown in the task details display may be truncated.\n"
        "\n";

    const char* const TASK_DETAIL_HELP_2 =
        "\x1B\x05" "S          " "\x1B\xFF" " Moves a pending task to the suspended tasks queue\n"
        "\x1B\x05" "BACKSPACE  " "\x1B\xFF" " Same as " "\x1B\x05" "S" "\x1B\xFF" "\n"
        "\x1B\x05" "P          " "\x1B\xFF" " Moves a suspended task to the pending tasks queue\n"
        "\x1B\x05" "INSERT     " "\x1B\xFF" " Same as " "\x1B\x05" "P" "\x1B\xFF" "\n"
        "\x1B\x05" "DEL        " "\x1B\xFF" " Terminates a running task\n";

    const char* const RSC_DETAIL_HELP_1 =
        "\x1B\x01" "Help - Resource details" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Resource details overview\n"
        "Navigation keys\n"
        "Commands\n"
        "\n"
        "\n"
        "\x1B\x01" "Resource details overview" "\x1B\xFF" "\n"
        "\n"
        "The Resource details display shows information about a resource. Typically, you "
        "access this display from the resource list page while in cursor mode, after "
        "pressing ENTER on the currently highlighted resource.\n"
        "The resource information shown is similar to what is shown in the resource list "
        "display but in an unabbreviated way.\n"
        "\n"
        "\n"
        "\x1B\x01" "Navigation Keys" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x05" "A          " "\x1B\xFF" " Shows the resource actions menu for the resource.\n"
        "            See Help index -> Resource actions for more details.\n"
        "\x1B\x05" "C          " "\x1B\xFF" " Shows the connection list for the resource.\n"
        "\x1B\x05" "V          " "\x1B\xFF" " Shows the volume list for the resource.\n"
        "\n"
        "\n"
        "\x1B\x01" "Commands" "\x1B\xFF" "\n"
        "\n"
        "In addition to DRBDmon commands (see Help index -> DRBDmon commands), the "
        "following DRBD commands are available within the resource details display:\n";

    const char* const VLM_DETAIL_HELP_1 =
        "\x1B\x01" "Help - Volume details" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Volume details overview\n"
        "Navigation keys\n"
        "Commands\n"
        "\n"
        "\n"
        "\x1B\x01" "Volume details overview" "\x1B\xFF" "\n"
        "\n"
        "The volume details display shows information about a resource's volume. "
        "Typically, you access this display from the volume list display while in cursor "
        "mode, after pressing ENTER on the currently highlighted volume. "
        "The volume information shown is similar to what is shown in the volume list "
        "display but in an unabbreviated way.\n"
        "\n"
        "\n"
        "\x1B\x01" "Navigation Keys" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x05" "A          " "\x1B\xFF" " Shows the volume actions menu for the volume.\n"
        "            See Help index -> Volume actions for more details.\n"
        "\n"
        "\n"
        "\x1B\x01" "Commands" "\x1B\xFF" "\n"
        "\n"
        "In addition to DRBDmon commands (see Help index -> DRBDmon commands), the "
        "following DRBD commands are available within the volume details display:\n";

    const char* const CON_DETAIL_HELP_1 =
        "\x1B\x01" "Help - Connection details" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Connection details overview\n"
        "Navigation keys\n"
        "Commands\n"
        "\n"
        "\n"
        "\x1B\x01" "Connection details overview" "\x1B\xFF" "\n"
        "\n"
        "The connection details display shows information about a resource's connection "
        "from the local node to a peer node. Typically, you access this display from the "
        "connection list display while in cursor mode, after pressing ENTER on the "
        "currently highlighted connection. "
        "The connection information shown is similar to what is shown in the connection "
        "list display but in an unabbreviated way.\n"
        "\n"
        "\n"
        "\x1B\x01" "Navigation Keys" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x05" "A          " "\x1B\xFF" " Shows the connection actions menu for the connection\n"
        "            See Help index -> Connection actions for more details.\n"
        "\x1B\x05" "V          " "\x1B\xFF" " Shows the peer volume list\n"
        "\n"
        "\n"
        "\x1B\x01" "Commands" "\x1B\xFF" "\n"
        "\n"
        "In addition to DRBDmon commands (see Help index -> DRBDmon commands), the "
        "following DRBD commands are available within the connection details display:\n";

    const char* const RSC_ACT_HELP_1 =
        "\x1B\x01" "Help - Resource actions" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Resource actions overview\n"
        "Resource actions\n"
        "\n"
        "\n"
        "\x1B\x01" "Resource actions overview" "\x1B\xFF" "\n"
        "\n"
        "The resource actions display shows a menu of actions that you can choose from to "
        "affect the selected resource. Typically, you access this display from the "
        "resource details display. Actions correspond to various drbdadm commands.\n"
        "\n"
        "\n"
        "\x1B\x01" "Resource actions" "\x1B\xFF" "\n"
        "\n"
        "The resource actions available are:\n"
        "\x1B\x04" "Start resource" "\x1B\xFF" "\n"
        "    Start the resource on the local node\n"
        "\x1B\x04" "Stop resource" "\x1B\xFF" "\n"
        "    Stop the resource on the local node\n"
        "\x1B\x04" "Adjust resource" "\x1B\xFF" "\n"
        "    Adjust the resource on the local node, for example, after a DRBD resource configuration change\n"
        "\x1B\x04" "Adjust resource, skip disk actions" "\x1B\xFF" "\n"
        "    Adjust the resource on the local node, but skip disk operations (e.g., do not attach the disk)\n"
        "\x1B\x04" "Adjust resource, skip network actions" "\x1B\xFF" "\n"
        "    Adjust the resource on the local node, but skip network operations "
        "(e.g., do not connect to peer nodes)\n"
        "\x1B\x04" "Adjust resource, skip disk & network actions" "\x1B\xFF" "\n"
        "    Adjust the resource on the local node, but skip disk operations and network operations "
        "(e.g., do not attach the disk and do not connect to peer nodes)\n"
        "\x1B\x04" "Make primary" "\x1B\xFF" "\n"
        "    Make the local node primary for the resource\n"
        "\x1B\x04" "Make secondary" "\x1B\xFF" "\n"
        "    Make the local node secondary for the resource\n"
        "\x1B\x04" "Connect" "\x1B\xFF" "\n"
        "    Connect the local node to the resource\n"
        "\x1B\x04" "Disconnect" "\x1B\xFF" "\n"
        "    Disconnect the local node from the resource\n"
        "\x1B\x04" "Run verification" "\x1B\xFF" "\n"
        "    Verifies that the data on this node matches the data on a peer node\n"
        "\x1B\x04" "Pause resynchronization" "\x1B\xFF" "\n"
        "    Pauses the local node's resource synchronization with peer nodes\n"
        "\x1B\x04" "Resume resynchronization" "\x1B\xFF" "\n"
        "    Resumes the local node's resource synchronization with peer nodes\n"
        "\x1B\x04" "Force make primary" "\x1B\xFF" "\n"
        "    \x1B\x03" "CAUTION:" "\x1B\xFF This may result in overwriting the data on peer volumes\n"
        "\x1B\x04" "Discard & resolve split-brain" "\x1B\xFF" "\n"
        "    \x1B\x03" "CAUTION:" "\x1B\xFF Same as connect, but forces the local node to discard its "
        "data modifications for the resource\n"
        "\x1B\x04" "Invalidate & resynchronize" "\x1B\xFF" "\n"
        "    \x1B\x03" "CAUTION:" "\x1B\xFF Invalidates the local node's data for the resource, forcing a "
        "resynchronization\n";

    const char* const VLM_ACT_HELP_1 =
        "\x1B\x01" "Help - Volume actions" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Volume actions overview\n"
        "Volume actions\n"
        "\n"
        "\n"
        "\x1B\x01" "Volume actions overview" "\x1B\xFF" "\n"
        "\n"
        "The volume actions display shows a menu of actions that you can choose from to "
        "affect the selected volume for a given resource. Typically, you access this "
        "display from the volume details display. Actions correspond to various drbdadm "
        "and drbdsetup commands.\n"
        "\n"
        "\n"
        "\x1B\x01" "Volume actions" "\x1B\xFF" "\n"
        "\n"
        "The volume actions available are:\n"

        "\x1B\x04" "Attach" "\x1B\xFF" "\n"
        "    Attach the local backing storage device\n"

        "\x1B\x04" "Detach" "\x1B\xFF" "\n"
        "    Detach the local backing storage device\n"

        "\x1B\x04" "Resize" "\x1B\xFF" "\n"
        "    Resizes the DRBD volume after a change of the size of its backing storage\n"

        "\x1B\x04" "Invalidate" "\x1B\xFF" "\n"
        "    \x1B\x03" "CAUTION:" "\x1B\xFF Invalidates the local node's data for the volume, "
        "forcing a resynchronization if connected\n";

    const char* const CON_ACT_HELP_1 =
        "\x1B\x01" "Help - Connection actions" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Connection actions overview\n"
        "Connection actions\n"
        "\n"
        "\n"
        "\x1B\x01" "Connection actions overview" "\x1B\xFF" "\n"
        "\n"
        "The connection actions display shows a menu of actions that you can choose from "
        "to affect the selected connection between the local node and a peer node for a "
        "given resource. Typically, you access this display from the connection details "
        "display. Actions correspond to various drbdadm or drbdsetup commands.\n"
        "\n"
        "\n"
        "\x1B\x01" "Connection actions" "\x1B\xFF" "\n"
        "\n"
        "The connection actions available are:\n"
        "\x1B\x04" "Connect" "\x1B\xFF" "\n"
        "    Connects to the peer node\n"
        "\x1B\x04" "Disconnect" "\x1B\xFF" "\n"
        "    Disconnects from the peer node\n"
        "\x1B\x04" "Connect & resolve split-brain" "\x1B\xFF" "\n"
        "    Same as connect, but forces the local node to discard its data modifications for the resource. "
        "This command is normally used to discard changes that are the result of a split brain situation.\n";

    const char* const MSG_LOG_HELP_1 =
        "\x1B\x01" "Help - Message log" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Message log overview\n"
        "Navigation keys\n"
        "\n"
        "\n"
        "\x1B\x01" "Message log overview" "\x1B\xFF" "\n"
        "\n"
        "The message log display shows a list of DRBD log events and a summary of "
        "details about each event. Typically, you access this display from the main menu "
        "display. The summarized details shown for each log event include: the severity "
        "level of the event, the time of the event, and the first line of the event's log message. "
        "The first line of the log message will be truncated if it is too long to fit on one line. "
        "The full log message can be displayed using the message details display.\n"
        "\n";

    const char* const MSG_LOG_HELP_2 =
        "\n"
        "In cursor navigation mode:\n"
        "\x1B\x05" "ARROW UP   " "\x1B\xFF" " Move cursor to next log event above the cursor\n"
        "\x1B\x05" "ARROW DOWN " "\x1B\xFF" " Move cursor to next log event below the cursor\n"
        "\x1B\x05" "ENTER      " "\x1B\xFF" " Show message details for the highlighted log event\n"
        "\x1B\x05" "SPACE      " "\x1B\xFF" " Toggle log event selection\n"
        "\x1B\x05" "F4         " "\x1B\xFF" " Clear selection\n"
        "\x1B\x05" "DEL        " "\x1B\xFF" " Delete the highlighted entry, or all selected entries if multiple "
        "entries have been selected\n";

    const char* const MSG_DETAIL_HELP_1 =
        "\x1B\x01" "Help - Message details" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Message details overview\n"
        "Navigation keys\n"
        "\n"
        "\n"
        "\x1B\x01" "Message details overview" "\x1B\xFF" "\n"
        "\n"
        "The message details display shows the alert level, date, time and message of a log entry. Messages "
        "that consist of multiple lines of text and messages that are too long for display in the list shown "
        "by the message log display can be viewed in full in the message details display.\n"
        "\n"
        "\n";

    const char* const CONF_HELP_1 =
        "\x1B\x01" "Help - Configuration" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Configuration settings\n"
        "Changing the configuration from the command line\n"
        "\n"
        "\n"
        "\x1B\x01" "Configuration settings" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x04" "Mouse navigation" "\x1B\xFF" "\n"
        "    Enables navigation by mouse. If disabled, in most terminals, the mouse can instead be used "
        "to mark displayed text for copying. If enabled, the displays react to clicks in various areas.\n"
        "\x1B\04" "Display interval" "\x1B\xFF" "\n"
        "    Set the interval between display updates caused by changes of the DRBD state. This can be useful "
        "if DRBDmon is displayed remotely, for example, through an SSH connection with limited bandwidth or "
        "high latency.\n"
        "\x1B\x04" "Discard successfully completed tasks" "\x1B\xFF" "\n"
        "    Instead of moving task entries of completed tasks that ended with an exit code of 0 to the "
        "finished tasks queue, discards those task entries\n"
        "\x1B\x04" "Discard all completed tasks" "\x1B\xFF" "\n"
        "    Discards task entries upon completion of the task, instead of moving them to the finished tasks queue\n"
        "\x1B\x04" "Suspend new tasks" "\x1B\xFF" "\n"
        "    Instead of starting new tasks immediately or moving the associated task entries into the pending tasks "
        "queue, places new task entries into the suspended tasks queue, from where they can either be manually moved "
        "to the pending tasks queue, or be manually discarded\n"
        "\x1B\x04" "Active tasks concurrency" "\x1B\xFF" "\n"
        "    Sets the number of tasks that can run concurrently\n"
        "\x1B\x04" "Color scheme" "\x1B\xFF" "\n"
        "    Sets the display color scheme\n"
        "\x1B\x04" "Character set" "\x1B\xFF" "\n"
        "    Sets the display character set\n"
        "\n"
        "\n"
        "\x1B\x01" "Changing the configuration from the command line" "\x1B\xFF" "\n"
        "\n"
        "The persistent DRBDmon configuration can be displayed and changed using command line arguments.\n"
        "\n"
        "The following configuration commands are available:\n"
        "\x1B\x04" "settings" "\x1B\xFF" "\n"
        "    Displays the current configuration.\n"
        "    If a configuration file is present, the persistent configuration is loaded and displayed. If there is "
        "no configuration file or the configuration file is inaccessible, the default configuration is displayed.\n"
        "\x1B\x04" "get " "\x1B\x05" "key" "\x1B\xFF" "\n"
        "    Shows the value set for the specified " "\x1B\x05" "key" "\x1B\xFF" "\n"
        "\x1B\x04" "set " "\x1B\x05" "key value" "\x1B\xFF" "\n"
        "    Sets the specified " "\x1B\x05" "value" "\x1B\xFF" " on the entry identified by the specified "
        "\x1B\x05" "key" "\x1B\xFF" "\n"
        "\n"
        "If the " "\x1B\x04" "set" "\x1B\xFF" " command is used, but no configuration file exists, then a "
        "new configuration file is created.\n"
        "\n"
        "Deleting the configuration file effectively resets the configuration to the default values.\n";

    const char* const GENERAL_HELP_1 =
        "\x1B\x01" "General help" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "DRBDmon Overview\n"
        "Navigating DRBDmon displays\n"
        "Mouse navigation\n"
        "Using the DRBDmon command line\n"
        "\n"
        "\n"
        "\x1B\x01" "DRBDmon overview" "\x1B\xFF" "\n"
        "\n"
        "DRBDmon is a utility to monitor and manage DRBD resources.\n"
        "\n"
        "\n"
        "\x1B\x01" "Navigating DRBDmon displays" "\x1B\xFF" "\n"
        "\n"
        "DRBDmon functions with the concept of a display stack, where navigating to a display puts that display "
        "on top of DRBDmon's current display, and closing a display returns you to the previous display. Various "
        "hotkeys, menu items or items clickable by mouse on a display will open another display. Most displays are "
        "also directly accessible from the main menu, which can be opened from any display by pressing the "
        "\x1B\x05" "F2" "\x1B\xFF function key. Displays that can be navigated to directly also show a display ID "
        "in the upper left corner below the title bar, and this display ID can be used with the " "\x1B\x04"
        "/display" "\x1B\xFF command to open that display. A display is closed by pressing the \x1B\x05" "F10"
        "\x1B\xFF function key. Closing all displays takes you back to the main menu.\n"
        "\n"
        "Some displays, such as, for example, the various DRBD object lists or message lists, support a cursor "
        "navigation mode where a cursor can be used to highlight and track list items. In contrast to the usual "
        "page navigation mode, the display will automatically switch to the page that contains the item under the "
        "cursor in cursor navigation mode.\n"
        "\n"
        "\n"
        "\x1B\x01" "Mouse navigation" "\x1B\xFF" "\n"
        "\n"
        "If mouse navigation is enabled in the DRBDmon configuration, and provided that the terminal that is used "
        "to run DRBDmon supports mouse reporting, various items in DRBDmon can be clicked by using the mouse to "
        "navigate or to perform actions. In most terminals, mouse navigation prevents the selection of text as a "
        "side effect. Mouse navigation can be turned off temporarily in the DRBDmon configuration for selecting "
        "and copying text displayed by DRBDmon.\n"
        "\n"
        "\n"
        "\x1B\x01" "Using the DRBDmon command line" "\x1B\xFF" "\n"
        "\n"
        "Typing the slash (" "\x1B\x05" "/" "\x1B\xFF" ") character places the cursor on the command line. "
        "DRBDmon commands and DRBD commands can be entered on the command line. While a command is typed, a pane "
        "at the bottom of the screen lists the commands that start with what has been typed so far, with the "
        "syntax of their arguments and a short description if there is enough room. Clicking a command in the "
        "pane puts it on the command line.\n"
        "If only a single command starts with the typed word, the rest of the command is displayed in grey after "
        "the cursor. Pressing " "\x1B\x05" "TAB" "\x1B\xFF" " completes the command and adds a space, so that "
        "the arguments can be typed next. If there are multiple possible commands, " "\x1B\x05" "TAB" "\x1B\xFF"
        " completes as much of the command as all of them have in common. Entering a space character after the "
        "first word on the command line completes the command in the same way. At the end of the command line, "
        "the " "\x1B\x05" "right arrow" "\x1B\xFF" " and " "\x1B\x05" "END" "\x1B\xFF" " keys accept the "
        "grey completion without adding a space.\n"
        "After the command and a space, " "\x1B\x05" "TAB" "\x1B\xFF" " completes the command's argument in "
        "the same way, and the pane lists the possible arguments: display identifiers, color schemes, character "
        "sets, the names of resources and connections, volume numbers and minor numbers, or the items of the list "
        "that the display shows. Arguments of DRBD commands are completed part by part, like "
        "resource:connection/volume; if another part must follow, completing a part also adds the "
        "\x1B\x05" ":" "\x1B\xFF" " or " "\x1B\x05" "/" "\x1B\xFF" " that separates it.\n"
        "DRBD commands can be entered preceded by only a single slash for convenience. Using two slashes limits "
        "the command completion and the list of commands to DRBD commands.\n"
        "Regardless of any other possible matches, " "\x1B\x04" "/d" "\x1B\xFF" " is always interpreted as the "
        "\x1B\x04" "/display" "\x1B\xFF" " command by the command completion function.\n"
        "Command line entry can be canceled by pressing the " "\x1B\x05" "F12" "\x1B\xFF "
        "function key, or by deleting all contents from the command line.\n";

    const char* const INSERT_NAV_HELP_1 =
        "\x1B\x01" "Navigation Keys" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x05" "PAGE UP    " "\x1B\xFF" " Show previous page, if multiple pages\n"
        "\x1B\x05" "PAGE DOWN  " "\x1B\xFF" " Show next page, if multiple pages\n"
        "\x1B\x05" "F1         " "\x1B\xFF" " Show help text\n"
        "            Pressing " "\x1B\x05" "F1" "\x1B\xFF" " again from the help text display shows the "
        "help index menu.\n"
        "\x1B\x05" "F2         " "\x1B\xFF" " Show the main menu\n"
        "\x1B\x05" "F3         " "\x1B\xFF" " Exit DRBDmon\n"
        "\x1B\x05" "F5         " "\x1B\xFF" " Refresh display\n"
        "\x1B\x05" "F6" "\x1B\xFF" " x       " " Go to page number x.\n"
        "            \x1B\x05" "ENTER" "\x1B\xFF" " or " "\x1B\x05" "TAB" "\x1B\xFF" " confirm page number entry\n"
        "            \x1B\x05" "F12" "\x1B\xFF" " cancels page number entry\n"
        "\x1B\x05" "F10        " "\x1B\xFF" " Close display\n"
        "\x1B\x05" "/          " "\x1B\xFF" " Go to the command line entry field\n"
        "            \x1B\x05" "F12" "\x1B\xFF" " cancels command line entry\n";

    const char* const INSERT_NAV_LIST_HELP_1 =
        "\x1B\x05" "TAB        " "\x1B\xFF" " Toggle navigation mode between Page and Cursor\n"
        "\x1B\x05" "F4         " "\x1B\xFF" " Clear selection\n"
        "\n"
        "In cursor navigation mode:\n"
        "\x1B\x05" "SPACE      " "\x1B\xFF" " Toggle highlighted item selection\n"
        "\x1B\x05" "ARROW UP   " "\x1B\xFF" " Move cursor to next item above the cursor\n"
        "\x1B\x05" "ARROW DOWN " "\x1B\xFF" " Move cursor to next item below the cursor\n";

    const char* const INSERT_RSC_CMD_HELP_1 =
        "\x1B\x04" "//start        " "\x1B\xFF" "\n"
        "    Start the resource on the local node\n"

        "\x1B\x04" "//stop         " "\x1B\xFF" "\n"
        "    Stop the resource on the local node\n"

        "\x1B\x04" "//adjust       " "\x1B\xFF" "\n"
        "    Adjust the resource on the local node, for example, after a DRBD resource configuration change\n"

        "\x1B\x04" "//primary      " "\x1B\xFF" "\n"
        "    Make the local node primary for the resource\n"

        "\x1B\x04" "//secondary    " "\x1B\xFF" "\n"
        "    Make the local node secondary for the resource\n";

    const char* const INSERT_VLM_CMD_HELP_1 =
        "\x1B\x04" "//attach       " "\x1B\xFF" "\n"
        "    Attach the local backing storage device\n"

        "\x1B\x04" "//detach       " "\x1B\xFF" "\n"
        "    Detach the local backing storage device\n"

        "\x1B\x04" "//invalidate   " "\x1B\xFF" "\n"
        "    \x1B\x03" "CAUTION:" "\x1B\xFF Invalidates the local node's data for the volume, "
        "forcing a resynchronization if connected\n";

    const char* const INSERT_CON_CMD_HELP_1 =
        "\x1B\x04" "//connect" "\x1B\xFF" "\n"
        "    Connects to the peer node\n"

        "\x1B\x04" "//connect-discard" "\x1B\xFF" "\n"
        "    Same as connect, but forces the local node to discard its data modifications for the resource. "
        "This command is normally used to discard changes that are the result of a split brain situation.\n"

        "\x1B\x04" "//disconnect" "\x1B\xFF" "\n"
        "    Disconnects from the peer node\n"

        "\x1B\x04" "//force-disconnect" "\x1B\xFF" "\n"
        "    Forces disconnection from the peer node. The effect on the state of the DRBD resource is equivalent "
        "to the effect of a failed network connection.\n";

    const char* const INSERT_PEER_VLM_CMD_HELP_1 =
        "\x1B\x04" "//pause-sync" "\x1B\xFF" "\n"
        "    Pauses an active resynchronization to or from the peer node. Note that this may not stop the "
        "resynchronization process if other nodes are available as data source or data target for the "
        "resynchronization.\n"

        "\x1B\x04" "//resume-sync" "\x1B\xFF" "\n"
        "    Resumes a previously paused resynchronization to or from the peer node. This command must be "
        "executed on the same node where the pause-sync command was executed.\n"

        "\x1B\x04" "//verify" "\x1B\xFF" "\n"
        "    Begins an online verification process, comparing data on the local node's volume with data on "
        "the remote (peer) node's volume\n"

        "\x1B\x04" "//invalidate-remote" "\x1B\xFF" "\n"
        "    \x1B\x03" "CAUTION:" "\x1B\xFF Invalidates the remote (peer) node's data for the volume, "
        "forcing a resynchronization\n";

    const char* const DRBDMON_CMD_HELP_1 =
        "\x1B\x01" "Help - DRBDmon commands" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Description of available commands\n"
        "\n"
        "\n"
        "\x1B\x01" "Description of available commands" "\x1B\xFF" "\n"
        "\n"
        "The following DRBDmon commands are available:\n"
        "\n"

        "\x1B\x04" "/display" "\x1B\xFF" "\n"
        "    Switches to the display the identifier of which is specified in the argument to the command. "
        "The identifier of a display is shown below the title bar in the upper left corner of the "
        "respective display.\n"
        "    Example: /display main\n"
        "        Switches to the main menu display\n"
        "    The string " "\x1B\x04" "/d" "\x1B\xFF" " always completes to the " "\x1B\x04" "/display" "\x1B\xFF"
        " command for convenience.\n"
        "\n"

        "\x1B\x04" "/refresh" "\x1B\xFF" "\n"
        "    Refreshes (clears and redraws) the display\n"
        "\n"

        "\x1B\x04" "/page" "\x1B\xFF" "\n"
        "    Switches a multiple-page display to the specified page number.\n"
        "    The keyword " "\x1B\x04" "LAST" "\x1B\xFF" " switches to the last page, and on displays that "
        "support auto-scrolling, it also enables auto-scrolling to the last page.\n"
        "\n"

        "\x1B\x04" "/cursor" "\x1B\xFF" "\n"
        "    On the resource list and connection list displays, puts the cursor on the list item that matches "
        "the string you specify. "
        "You can use asterisk (*) wildcard characters in the string. If your string with a wildcard character "
        "matches more than one list item, the cursor will be put on the first item that matches. For example, if "
        "given a connection list of \"node-1\", \"node-2\", and \"node-3\", the command "
        "\x1B\x04" "/cursor node*" "\x1B\xFF" " "
        "would put the cursor on the \"node-1\" connection.\n"
        "    If no list item matches your specified string with a wildcard character, the command is rejected.\n"
        "    If no wildcard characters are present in the string, the behavior is identical to the "
        "\x1B\x04" "/resource" "\x1B\xFF" " command on the resource list display, and identical to the "
        "\x1B\x04" "/connection" "\x1B\xFF" " command on the connection list display.\n"
        "    On the volume list display, the behavior is always identical to the "
        "\x1B\x04" "/volume" "\x1B\xFF" " command.\n"
        "    On the peer volume list display, the behavior is always identical to the "
        "\x1B\x04" "/peer-volume" "\x1B\xFF" " command.\n"
        "\n"

        "\x1B\x04" "/resource <resource-name>" "\x1B\xFF" "\n"
        "    Puts the cursor on the specified resource if on the resource list (RSCL) display. "
        "If on a different list or details display, the display will show items or details related to the "
        "specified resource, if applicable.\n"
        "\n"

        "\x1B\x04" "/connection <connection-name>" "\x1B\xFF" "\n"
        "    Puts the cursor on the specified connection if on the connection list (CONL) display. "
        "If on a different list or details display, the display will show items or details related to the "
        "specified connection, if applicable.\n"
        "\n"

        "\x1B\x04" "/volume <volume-number>" "\x1B\xFF" "\n"
        "    Puts the cursor on the specified volume if on the volume list (VLML) display. "
        "If on a different list or details display, the display will show items or details related to the "
        "specified volume, if applicable.\n"
        "\n"

        "\x1B\x04" "/peer-volume <volume-number>" "\x1B\xFF" "\n"
        "    Puts the cursor on the specified peer volume if on the peer volume list (PVLML) display. "
        "If on a different list or details display, the display will show items or details related to the "
        "specified peer volume, if applicable.\n"
        "\n"

        "\x1B\x04" "/minor-nr <number>" "\x1B\xFF" "\n"
        "    Changes the display context to show items or details related to the resource that contains the "
        "volume with the specified block device minor number (as if by the " "\x1B\x04" "/resource" "\x1B\xFF"
        " command), and positions the cursor on the volume with that "
        "minor number, if applicable.\n"
        "\n"

        "\x1B\x04" "/close" "\x1B\xFF" "\n"
        "    Closes the current display\n"
        "\n"

        "\x1B\x04" "/select <string or number>" "\x1B\xFF" "\n"
        "    Select all items of a list display that match the specified string "
        "(or number for volume related list displays). "
        "You can use asterisk (*) wildcard characters in the string. "
        "This works similarly to as described in the " "\x1B\x04" "/cursor" "\x1B\xFF" " command.\n"
        "    If a specified string with wildcards does not match any list items, the command is rejected.\n"
        "\n"

        "\x1B\x04" "/select-all" "\x1B\xFF" "\n"
        "    Selects all items of a list display. For example, running the " "\x1B\x04" "/select-all" "\x1B\xFF" " "
        "command from the resource list display selects all resources. If only items with warnings or alerts "
        "are displayed due to a problem mode having been selected, only those items are selected.\n"
        "\n"

        "\x1B\x04" "/select *" "\x1B\xFF" "\n"
        "    Effectively the same as " "\x1B\x04" "/select-all" "\x1B\xFF" " for \"string\" list items such as "
        "resources and connections. "
        "If a specified string or number does not match any list items, the command is rejected.\n"
        "    Not supported for volume list items, as no pattern matching is performed for volume numbers - use the "
        "\x1B\x04" "/select-all" "\x1B\xFF" " command instead.\n"
        "\n"

        "\x1B\x04" "/deselect <string or number>" "\x1B\xFF" "\n"
        "    Deselect all items of a list display that match the specified string "
        "(or number for volume related list displays). You can use asterisk (*) wildcard characters "
        "in the string. This works similarly to as described in the " "\x1B\x04" "/cursor" "\x1B\xFF" " command. "
        "If a specified string or number does not match any list items, the command is rejected.\n"
        "\n"

        "\x1B\x04" "/deselect-all" "\x1B\xFF" "\n"
        "    Deselects all selected items of a list display.\n"
        "\n"

        "\x1B\x04" "/deselect *" "\x1B\xFF" "\n"
        "    Effectively the same as " "\x1B\x04" "/deselect-all" "\x1B\xFF" " for \"string\" list items such as "
        "resources and connections.\n"
        "    Not supported for volume list items, as no pattern matching is performed for volume numbers - use the "
        "\x1B\x04" "/deselect-all" "\x1B\xFF" " command instead.\n"
        "\n"

        "\x1B\x04" "/clear-selection" "\x1B\xFF" "\n"
        "    Same as " "\x1B\x04" "/deselect-all" "\x1B\xFF" "\n"
        "\n"

        "\x1B\x04" "/colors" "\x1B\xFF" "\n"
        "    Temporarily sets the selected color scheme.\n"
        "    Available color schemes are:\n"
        "        DARK256\n"
        "            256 colors scheme for terminals with a dark background color\n"
        "        DARK16\n"
        "            16 colors scheme for terminals with a dark background color\n"
        "        LIGHT256\n"
        "            256 colors scheme for terminals with a light background color\n"
        "        LIGHT16\n"
        "            16 colors scheme for terminals with a light background color\n"
        "        DEFAULT\n"
        "            Default color scheme\n"
        "\n"

        "\x1B\x04" "/charset" "\x1B\xFF" "\n"
        "    Temporarily sets the selected character set.\n"
        "    Available character sets are:\n"
        "        UNICODE\n"
        "            Unicode character set (UTF-8)\n"
        "        UTF-8\n"
        "            Same as " "\x1B\x04" "UNICODE" "\x1B\xFF" "\n"
        "        ASCII\n"
        "            ASCII character set\n"
        "        DEFAULT\n"
        "            Default character set\n"
        "\n"

        "\x1B\x04" "/exit" "\x1B\xFF" "\n"
        "    Exits DRBDmon\n";

    const char* const DRBD_CMD_HELP_1 =
        "\x1B\x01" "Help - DRBD commands" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Usage of DRBD commands\n"
        "Description of available commands\n"
        "\n"
        "\n"
        "\x1B\x01" "Usage of DRBD commands" "\x1B\xFF" "\n"
        "\n"
        "DRBD commands can be used in two ways:\n"
        "    - In the context of the currently highlighted or selected item(s)\n"
        "    - With an argument specifying the DRBD resource, connection or volume for the command\n"
        "\n"
        "If a command is entered without any arguments, it will affect the item under the cursor, or, if "
        "there is a selection of multiple items, the selected items. A suitable item must be selected for "
        "the command to be able to be executed.\n"
        "\n"
        "\n"
        "\x1B\x01" "Description of available commands" "\x1B\xFF" "\n"
        "\n"

        "\x1B\x04" "//start" "\x1B\xFF" "\n"
        "    Starts a DRBD resource\n"

        "\x1B\x04" "//stop" "\x1B\xFF" "\n"
        "    Stops a DRBD resource\n"

        "\x1B\x04" "//up" "\x1B\xFF" "\n"
        "    Same as " "\x1B\x04" "//start" "\x1B\xFF" "\n"

        "\x1B\x04" "//down" "\x1B\xFF" "\n"
        "    Same as " "\x1B\x04" "//stop" "\x1B\xFF" "\n"

        "\x1B\x04" "//adjust" "\x1B\xFF" "\n"
        "    Adjusts a DRBD resource, in order to make its runtime state match the settings in its "
        "configuration file. This command can also be used instead of the " "\x1B\x04" "//start" "\x1B\xFF" " "
        "(or " "\x1B\x04" "//up" "\x1B\xFF" " command) to start resources, and is a safer alternative, because "
        "it can also be used on resources that are already started, whereas issuing a "
        "\x1B\x04" "//start" "\x1B\xFF" " "
        "command for a resource that is already started causes the command to fail." "\n"

        "\x1B\x04" "//primary" "\x1B\xFF" "\n"
        "    Promotes a DRBD resource to the Primary role on the local node\n"

        "\x1B\x04" "//force-primary" "\x1B\xFF" "\n"
        "    Forces promotion of an inconsistent or outdated DRBD resource to the Primary role\n"

        "\x1B\x04" "//secondary" "\x1B\xFF" "\n"
        "    Demotes a DRBD resource to the Secondary role\n"

        "\x1B\x04" "//force-secondary" "\x1B\xFF" "\n"
        "    Forces demotion of a DRBD resource to the Secondary role\n"

        "\x1B\x04" "//connect" "\x1B\xFF" "\n"
        "    Connects a resource's replication link\n"

        "\x1B\x04" "//disconnect" "\x1B\xFF" "\n"
        "    Disconnects a resource's replication link\n"

        "\x1B\x04" "//force-disconnect" "\x1B\xFF" "\n"
        "    Forces disconnection of a resource's replication link\n"

        "\x1B\x04" "//attach" "\x1B\xFF" "\n"
        "    Attaches local backing storage to a DRBD volume\n"

        "\x1B\x04" "//detach" "\x1B\xFF" "\n"
        "    Detaches local backing storage from a DRBD volume\n"

        "\x1B\x04" "//connect-discard" "\x1B\xFF" "\n"
        "    Connects a resource's replication link and discard the local volumes' data changes, which will cause it "
        "to resynchronize with the volumes of a peer node's resource to resolve a split-brain situation\n"

        "\x1B\x04" "//verify" "\x1B\xFF" "\n"
        "    Starts a DRBD verification process to compare the data on the local volume to the data on the volume "
        "of a peer node's resource\n"

        "\x1B\x04" "//pause-sync" "\x1B\xFF" "\n"
        "    Pauses resynchronization of a volume\n"

        "\x1B\x04" "//resume-sync" "\x1B\xFF" "\n"
        "    Resumes resynchronization of a volume\n"

        "\x1B\x04" "//invalidate" "\x1B\xFF" "\n"
        "    Invalidates the data on a local DRBD volume, thereby causing a full resynchronization of the "
        "data using another node as the data source\n"

        "\x1B\x04" "//invalidate-remote" "\x1B\xFF" "\n"
        "    Invalidates the data on a peer node's DRBD volume, thereby causing a full resynchronization of the data "
        "on the peer node's volume. You might think of this as an "
        "\"update peer volume data by using local volume data\" command.\n"
        "    (Same effect as running the " "\x1B\x04" "//invalidate" "\x1B\xFF" " command on the peer)\n";


    const char* const MAIN_MENU_HELP_1 =
        "\x1B\x01" "Help - Main menu" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Main menu overview\n"
        "Navigation keys\n"
        "\n"
        "\n"
        "\x1B\x01" "Main menu overview" "\x1B\xFF" "\n"
        "\n"
        "The main menu shows a selection of options that navigate to various displays or that perform a function. "
        "Items can be selected from the main menu by entering the item's identifier, which is displayed to the left "
        "of the item's title.\n"
        "\n"
        "\n"
        "\x1B\x01" "Navigation Keys" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x05" "F1         " "\x1B\xFF" " Show help text\n"
        "\x1B\x05" "F3         " "\x1B\xFF" " Exit DRBDmon\n"
        "\x1B\x05" "F5         " "\x1B\xFF" " Refresh display\n"
        "\x1B\x05" "F10        " "\x1B\xFF" " Close display, if opened on top of another display\n"
        "\x1B\x05" "/          " "\x1B\xFF" " Go to command line entry field\n"
        "            \x1B\x05" "F12" "\x1B\xFF" " cancels command line entry\n";

    const char* const SFLT_HELP_1 =
        "\x1B\x01" "Help - Selection filter" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Selection filter overview\n"
        "Restrict selection page\n"
        "Restrict filter matching page\n"
        "State filter pages\n"
        "Execute page\n"
        "Selection statistics page\n"
        "Navigation keys\n"
        "\n"
        "\n"
        "\x1B\x01" "Selection filter overview" "\x1B\xFF" "\n"
        "\n"
        "Selection filters allow the automatic selection or deselection of resources, volumes, connections and "
        "peer volumes based on various filter criteria, such as matching a specified name or number, being "
        "fully operational vs. degraded, or matching specified DRBD states.\n"
        "\n"
        "Selection and deselection operations are hierarchical. Selecting a volume or connection also selects "
        "the resource the volume or connection belong to, and selecting a peer volume also selects the connection "
        "and resource the peer volume belongs to. Deselecting a resource also deselects all of the resource's "
        "volumes, connections and peer volumes. Deselecting a connection also deselects all of the connection's "
        "peer volumes. "
        "For a resource to be selected, any selection criteria for subordinate objects like volumes, connections "
        "or peer volumes must match at least one of the resource's subordinate objects, and for connections to be "
        "selected, any selection criteria for peer volumes must match at least one of the connection's "
        "peer volumes.\n"
        "\n"
        "\n"
        "\x1B\x01" "Restrict selection page" "\x1B\xFF" "\n"
        "\n"
        "The criteria on this page allow to restrict applying selection filters to resources and connections"
        "that match specified name patters, and to volumes and peer volumes that match a specified volume number.\n"
        "\n"
        "\n"
        "\x1B\x01" "Restrict filter matching page" "\x1B\xFF" "\n"
        "\n"
        "The settings on this page allow refining an existing selection when selecting objects. Connections, "
        "volumes or peer volumes can be selected based on applying filter criteria to already selected objects. "
        "For example, peer volumes can be selected if a resource's already selected volumes match a "
        "specified state.\n"
        "\n"
        "\n"
        "\x1B\x01" "State filter pages" "\x1B\xFF" "\n"
        "\n"
        "Selection criteria can be defined for resources, volumes, connections and peer volumes. All of the "
        "criteria must match, except for disk state, connection state, and the peer volume's disk state and "
        "replication state fields.\n"
        "For example, if " "\x1B\x02" "Primary resources" "\x1B\xFF" " and "
        "\x1B\x02" "Resources with quorum" "\x1B\xFF" " are selected as filter criteria, a resource must have "
        "the DRBD Primary role and must have quorum to match. If "
        "\x1B\x02" "StandAlone" "\x1B\xFF" " and " "\x1B\x02" "Connecting" "\x1B\xFF" " are selected as "
        "filter criteria for a connection's state, then a connection will match if its connection state is "
        "any of those two states.\n"
        "If an " "\x1B\x02" "Invert" "\x1B\xFF" " option is selected, the selection criteria is inverted, "
        "for example, if disk states of " "\x1B\x02" "UpToDate" "\x1B\xFF" " and "
        "\x1B\x02" "Consistent" "\x1B\xFF" " are selected in combination with the "
        "\x1B\x02" "Invert disk state match" "\x1B\xFF" " option, a volume will match if its disk state is "
        "neither UpToDate nor Consistent.\n"
        "\n"
        "\n"
        "\x1B\x01" "Execute page" "\x1B\xFF" "\n"
        "\n"
        "This page contains the menu options for performing select and deselect operations, as well as for "
        "resetting the filter criteria."
        "\n"
        "\n"
        "\x1B\x01" "Selection statistics page" "\x1B\xFF" "\n"
        "\n"
        "This page shows statistics about currently selected objects as well as how the selection was affected"
        "by a select or deselect operation. Successfully performing a select or deselect operation switches "
        "to this page automatically. Information about how an operation affected the selection is discarded "
        "when navigating away from this page.\n"
        "\n";

    const char* const BULKA_HELP_1 =
        "\x1B\x01" "Help - Bulk actions" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Bulk actions overview\n"
        "Execute action pages\n"
        "Number of objects to skip/process\n"
        "Navigation keys\n"
        "\n"
        "\n"
        "\x1B\x01" "Bulk actions overview" "\x1B\xFF" "\n"
        "\n"
        "Bulk actions allow performing DRBD commands on selected resources, or on selected volumes, connection or "
        "peer volumes of multiple selected resources. Bulk actions can also be performed in batches on a specified "
        "range of selected objects. This can be useful, for example, if a resynchronization is to be performed "
        "on all selected volumes, to limit the number of volumes that are resynchronizing concurrently.\n"
        "\n"
        "\x1B\x01" "Execute action pages" "\x1B\xFF" "\n"
        "\n"
        "The pages titled \"Execute action ...\" list options for executing actions on selected resources, "
        "volumes, connections and peer volumes. All actions are subject to the settings for the number of "
        "objects to skip and process (see Number of objects to skip/process)\n"
        "\n"
        "The text field for an action program takes a fully qualified path to an executable program "
        "(typically a script) which will be called for each resource, volume, connection or peer volume, "
        "respectively, and will be passed information about those DRBD objects in environment variables.\n"
        "\n"
        "The environment variables passed to those action programs are:\n"
        "\n"
        "\x1B\x05" "For resource, volume, connection and peer volume action programs:" "\x1B\xFF" "\n"
        "\x1B\x02" "drbd_resource" "\x1B\xFF" "\n"
        "    The name of the DRBD resource\n"
        "\x1B\x02" "drbd_resource_role" "\x1B\xFF" "\n"
        "    The role of the DRBD resource:\n"
        "        Primary, Secondary or Unknown\n"
        "\x1B\x02" "drbd_resource_quorum" "\x1B\xFF" "\n"
        "    Whether or not the resource has quorum:\n"
        "        true or false\n"
        "\x1B\x05" "For volume and peer volume action programs:" "\x1B\xFF" "\n"
        "\x1B\x02" "drbd_volume_nr" "\x1B\xFF" "\n"
        "    The volume or peer volume number\n"
        "\x1B\x02" "drbd_volume_count" "\x1B\xFF" "\n"
        "    The DRBD resource's number of volumes, or the DRBD connection's number of peer volumes\n"
        "\x1B\x02" "drbd_volume_is_client" "\x1B\xFF" "\n"
        "    Whether or not the volume is a diskless client: true or false\n"
        "    If DRBD does not indicate explicitly that the volume is or is not a diskless client, "
        "the environment variable remains unset\n"
        "\x1B\x02" "drbd_volume_quorum" "\x1B\xFF" "\n"
        "    Whether or not the volume or peer volume has quorum:\n"
        "        true or false\n"
        "\x1B\x02" "drbd_volume_minor_nr" "\x1B\xFF" "\n"
        "    The minor number of the volume or peer volume\n"
        "\x1B\x02" "drbd_volume_disk_state" "\x1B\xFF" "\n"
        "    The disk state of the volume or peer volume\n"
        "\x1B\x02" "drbd_volume_repl_state" "\x1B\xFF" "\n"
        "    The replication state of the volume or peer volume\n"
        "    The replication state is typically only relevant for peer volumes.\n"
        "\x1B\x02" "drbd_volume_sync_perc" "\x1B\xFF" "\n"
        "    The completion percentage of a running resynchronization process:\n"
        "        0 - 100\n"
        "\x1B\x05" "For connection and peer volume action programs:" "\x1B\xFF" "\n"
        "\x1B\x02" "drbd_connection" "\x1B\xFF" "\n"
        "    The name of the DRBD connection's peer\n"
        "\x1B\x02" "drbd_connection_count" "\x1B\xFF" "\n"
        "    The number of peers the DRBD resource has configured connections to\n"
        "\x1B\x02" "drbd_connection_role" "\x1B\xFF" "\n"
        "    The DRBD resource role on the connection's peer\n"
        "\x1B\x02" "drbd_connection_state" "\x1B\xFF" "\n"
        "    The connection state of the DRBD connection\n"
        "\x1B\x02" "drbd_connection_sync_state" "\x1B\xFF" "\n"
        "    The synchronization state of the connection to the peer:\n"
        "        Resyncable, SplitBrain, Unrelated or Unknown\n"
        "\x1B\x02" "drbd_peer_volume_count" "\x1B\xFF" "\n"
        "    The DRBD connection's number of peer volumes\n"
        "\n"
        "\n"
        "\x1B\x01" "Number of objects to skip/process" "\x1B\xFF" "\n"
        "\n"
        "The settings titled \"Number of objects to skip\" and \"Number of objects to process\" allow performing "
        "bulk actions on a specified range of selected objects. First, the specified number of selected objects "
        "are skipped, meaning that no action is performed on those objects, and then the specified number of "
        "objects is processed, meaning that actions are performed on those objects. No actions are performed on"
        "the remaining selected objects.\n"
        "If a skip count was specified, and there are selected objects remaining that have not been processed, "
        "the skip count is automatically updated so that the next action will affect those objects that have not "
        "been processed yet.\n"
        "If no count is specified for the number of objects to process, an attempt will be made to perform actions "
        "on all selected objects, except for the ones to skip in case a skip count was specified. If bulk actions "
        "can not be performed on all objects, typically due to limitations on the queue size for external commands, "
        "the skip count will be updated automatically so that only those objects that have not been processed yet "
        "will be affected if the action is repeated later.\n"
        "\n"
        "Example:\n"
        "    With a selection of a total of 220 volumes in 60 resources, a configuration that specifies the "
        "number of objects to skip as 40 and the number of objects to process as 10 will cause a volume action "
        "to be performed on volumes number 40 to 49. The skip count will be then be updated to 50 automatically.\n"
        "\n";

    const char* const EXPS_HELP_1 =
        "\x1B\x01" "Help - Export selection" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Export selection overview\n"
        "Navigation keys\n"
        "\n"
        "\n"
        "\x1B\x01" "Export selection overview" "\x1B\xFF" "\n"
        "\n"
        "The export selection display allows exporting a list of currently selected objects to a text file. The"
        "export file will list one object per line.\n"
        "\n"
        "The serialization format used for exporting objects is:\n"
        "    for resources:\n"
        "        " "\x1B\x05" "resource_name" "\x1B\xFF" "\n"
        "    for volumes:\n"
        "        " "\x1B\x05" "resource_name" "\x1B\xFF" "/" "\x1B\x05" "volume_number" "\x1B\xFF" "\n"
        "    for connections:\n"
        "        " "\x1B\x05" "resource_name" "\x1B\xFF" ":" "\x1B\x05" "connection_name" "\x1B\xFF" "\n"
        "    for peer volumes:\n"
        "        " "\x1B\x05" "resource_name" "\x1B\xFF" ":" "\x1B\x05" "connection_name" "\x1B\xFF" "/" "\x1B\x05"
        "volume_number" "\x1B\xFF" "\n"
        "\n"
        "Only selected object types will be exported. Object types selected for export have to be part of the "
        "current selection to be exported, and subordinate objects that are not part of the current selection "
        "will not be exported (for example, to export a list of volumes, it is not sufficient to select "
        "resources only, the volumes of selected resources have to be selected as well to be exported).\n"
        "\n";

    const char* const IMPS_HELP_1 =
        "\x1B\x01" "Help - Import selection" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Import selection overview\n"
        "Navigation keys\n"
        "\n"
        "\n"
        "\x1B\x01" "Import selection overview" "\x1B\xFF" "\n"
        "\n"
        "The import selection display allows importing a text file containing a list of objects to select. The"
        "import file has to list one object per line.\n"
        "\n"
        "The serialization format used for importing objects is:\n"
        "    for resources:\n"
        "        " "\x1B\x05" "resource_name" "\x1B\xFF" "\n"
        "    for volumes:\n"
        "        " "\x1B\x05" "resource_name" "\x1B\xFF" "/" "\x1B\x05" "volume_number" "\x1B\xFF" "\n"
        "    for connections:\n"
        "        " "\x1B\x05" "resource_name" "\x1B\xFF" ":" "\x1B\x05" "connection_name" "\x1B\xFF" "\n"
        "    for peer volumes:\n"
        "        " "\x1B\x05" "resource_name" "\x1B\xFF" ":" "\x1B\x05" "connection_name" "\x1B\xFF" "/" "\x1B\x05"
        "volume_number" "\x1B\xFF" "\n"
        "\n"
        "Only selected object types will be imported.\n"
        "\n";

    const char* const OVRVW_HELP_1 =
        "\x1B\x01" "Help - DRBD state overview" "\x1B\xFF" "\n"
        "\n"
        "\x1B\x01" "Contents" "\x1B\xFF" "\n"
        "\n"
        "Overview of the DRBD state overview display\n"
        "Navigation keys\n"
        "\n"
        "\n"
        "\x1B\x01" "Overview of the DRBD state overview display" "\x1B\xFF" "\n"
        "\n"
        "The DRBD state overview display shows a summary of the current state of resources, volumes, "
        "connections and peer volumes. The prevalence and distribution of certain states in the system can "
        "provide hints on associated problem sources, for example, a high number of connections in the "
        "\x1B\x02" "Connecting" "\x1B\xFF" " state can indicate a network problem that prevents the "
        "DRBD replication link from connecting to peer nodes.\n"
        "\n"
        "Additionally, the DRBD state overview display provides a statistics page that lists the number "
        "of resources, volumes and connections configured on the local node.\n"
        "\n";

    const char* const OVRVW_HELP_2 =
        "\x1B\x05" "R          " "\x1B\xFF" " Refresh DRBD state analysis & statistics\n";

    void open_help_page(const id_type help_id, const ComponentsHub& dsp_comp_hub)
    {
        std::string& help_text = dsp_comp_hub.dsp_shared->help_text;

        help_text.clear();
        help_text.reserve(DFLT_HELP_TEXT_SPACE);

        switch (help_id)
        {
            case id_type::RSC_LIST:
            {
                help_text = helptext::RSC_LIST_HELP_1;
                help_text += helptext::RSC_LINE_HELP;
                help_text += '\n';
                help_text += helptext::INSERT_NAV_HELP_1;
                help_text += helptext::INSERT_NAV_LIST_HELP_1;
                help_text += '\n';
                help_text += helptext::RSC_LIST_HELP_2;
                help_text += helptext::INSERT_RSC_CMD_HELP_1;
                help_text += helptext::INSERT_CON_CMD_HELP_1;
                break;
            }
            case id_type::RSC_DETAIL:
            {
                help_text = helptext::RSC_DETAIL_HELP_1;
                help_text += helptext::INSERT_RSC_CMD_HELP_1;
                break;
            }
            case id_type::RSC_ACTIONS:
            {
                help_text = helptext::RSC_ACT_HELP_1;
                break;
            }
            case id_type::VLM_LIST:
            {
                help_text = helptext::VLM_LIST_HELP_1;
                help_text += helptext::RSC_LINE_HELP;
                help_text += helptext::VLM_LIST_HELP_2;
                help_text += helptext::VLM_LINE_HELP;
                help_text += '\n';
                help_text += helptext::INSERT_NAV_HELP_1;
                help_text += helptext::INSERT_NAV_LIST_HELP_1;
                help_text += helptext::VLM_LIST_HELP_3;
                help_text += helptext::INSERT_RSC_CMD_HELP_1;
                help_text += helptext::INSERT_VLM_CMD_HELP_1;
                break;
            }
            case id_type::VLM_DETAIL:
            {
                help_text = helptext::VLM_DETAIL_HELP_1;
                help_text += helptext::INSERT_RSC_CMD_HELP_1;
                help_text += helptext::INSERT_VLM_CMD_HELP_1;
                break;
            }
            case id_type::VLM_ACTIONS:
            {
                help_text = helptext::VLM_ACT_HELP_1;
                break;
            }
            case id_type::CON_LIST:
            {
                help_text = helptext::CON_LIST_HELP_1;
                help_text += helptext::RSC_LINE_HELP;
                help_text += helptext::CON_LIST_HELP_2;
                help_text += helptext::CON_LINE_HELP;
                help_text += '\n';
                help_text += helptext::INSERT_NAV_HELP_1;
                help_text += helptext::INSERT_NAV_LIST_HELP_1;
                help_text += helptext::CON_LIST_HELP_3;
                help_text += helptext::INSERT_RSC_CMD_HELP_1;
                help_text += helptext::INSERT_CON_CMD_HELP_1;
                break;
            }
            case id_type::CON_DETAIL:
            {
                help_text = helptext::CON_DETAIL_HELP_1;
                help_text += helptext::INSERT_RSC_CMD_HELP_1;
                help_text += helptext::INSERT_CON_CMD_HELP_1;
                break;
            }
            case id_type::CON_ACTIONS:
            {
                help_text = helptext::CON_ACT_HELP_1;
                break;
            }
            case id_type::PVLM_LIST:
            {
                help_text = helptext::PEER_VLM_LIST_HELP_1;
                help_text += helptext::RSC_LINE_HELP;
                help_text += helptext::PEER_VLM_LIST_HELP_2;
                help_text += helptext::CON_LINE_HELP;
                help_text += helptext::PEER_VLM_LIST_HELP_3;
                help_text += helptext::VLM_LINE_HELP;
                help_text += '\n';
                help_text += helptext::INSERT_NAV_HELP_1;
                help_text += helptext::INSERT_NAV_LIST_HELP_1;
                help_text += helptext::PEER_VLM_LIST_HELP_4;
                help_text += helptext::INSERT_RSC_CMD_HELP_1;
                help_text += helptext::INSERT_CON_CMD_HELP_1;
                help_text += helptext::INSERT_PEER_VLM_CMD_HELP_1;
                break;
            }
            case id_type::PVLM_DETAIL:
            {
                help_text = helptext::PEER_VLM_DETAIL_HELP_1;
                help_text += helptext::INSERT_RSC_CMD_HELP_1;
                help_text += helptext::INSERT_CON_CMD_HELP_1;
                help_text += helptext::INSERT_PEER_VLM_CMD_HELP_1;
                break;
            }
            case id_type::PVLM_ACTIONS:
            {
                help_text = helptext::PEER_VLM_ACT_HELP_1;
                break;
            }
            case id_type::MAIN_MENU:
            {
                help_text = MAIN_MENU_HELP_1;
                break;
            }
            case id_type::MESSAGE_LOG:
            {
                help_text = helptext::MSG_LOG_HELP_1;
                help_text += '\n';
                help_text += helptext::INSERT_NAV_HELP_1;
                help_text += helptext::INSERT_NAV_LIST_HELP_1;
                help_text += helptext::MSG_LOG_HELP_2;
                break;
            }
            case id_type::MESSAGE_DETAIL:
            {
                help_text = helptext::MSG_DETAIL_HELP_1;
                help_text += helptext::INSERT_NAV_HELP_1;
                break;
            }
            case id_type::TASK_QUEUE:
            {
                help_text = helptext::TASKQ_HELP_1;
                help_text += '\n';
                help_text += helptext::INSERT_NAV_HELP_1;
                help_text += helptext::INSERT_NAV_LIST_HELP_1;
                help_text += helptext::TASKQ_HELP_2;
                break;
            }
            case id_type::TASK_DETAIL:
            {
                help_text = helptext::TASK_DETAIL_HELP_1;
                help_text += helptext::INSERT_NAV_HELP_1;
                help_text += helptext::TASK_DETAIL_HELP_2;
                break;
            }
            case id_type::DRBDMON_COMMANDS:
            {
                help_text = helptext::DRBDMON_CMD_HELP_1;
                break;
            }
            case id_type::DRBD_COMMANDS:
            {
                help_text = helptext::DRBD_CMD_HELP_1;
                break;
            }
            case id_type::GENERAL_HELP:
            {
                help_text = helptext::GENERAL_HELP_1;
                break;
            }
            case id_type::CONF_HELP:
            {
                help_text = helptext::CONF_HELP_1;
                break;
            }
            case id_type::SFLT_HELP:
            {
                help_text = helptext::SFLT_HELP_1;
                help_text += helptext::INSERT_NAV_HELP_1;
                break;
            }
            case id_type::BULKA_HELP:
            {
                help_text = helptext::BULKA_HELP_1;
                help_text += helptext::INSERT_NAV_HELP_1;
                break;
            }
            case id_type::EXPS_HELP:
            {
                help_text = helptext::EXPS_HELP_1;
                help_text += helptext::INSERT_NAV_HELP_1;
                break;
            }
            case id_type::IMPS_HELP:
            {
                help_text = helptext::IMPS_HELP_1;
                help_text += helptext::INSERT_NAV_HELP_1;
                break;
            }
            case id_type::OVRVW_HELP:
                help_text = helptext::OVRVW_HELP_1;
                help_text += helptext::INSERT_NAV_HELP_1;
                help_text += helptext::OVRVW_HELP_2;
                break;
            default:
            {
                break;
            }
        }

        dsp_comp_hub.dsp_shared->help_text_updated = true;
        dsp_comp_hub.dsp_selector->switch_to_display(DisplayId::display_page::HELP_VIEWER);
    }
}
