# ____________________________________________________
# ESPHome sql_server component: sends queries and stored
# procedure calls to Microsoft SQL Server, using tdslite.
#
# Docs: https://tdslite.github.io/tdslite/latest/how-to/esphome/
#
# SPDX-License-Identifier:    MIT
# ____________________________________________________

import math
from pathlib import Path

from esphome import automation
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_PARAMETERS,
    CONF_PASSWORD,
    CONF_PORT,
    CONF_USERNAME,
    PLATFORM_ESP32,
    PLATFORM_HOST,
)
from esphome.core import CORE, Lambda
import esphome.final_validate as fv
from esphome.helpers import cpp_string_escape

CODEOWNERS = ["@mustafakemalgilor"]
DEPENDENCIES = ["network"]
# Several servers, or several logins on one: give each an id, and the
# actions an id, and the sensors a sql_server_id, to pick one
MULTI_CONF = True

CONF_HOST = "host"
CONF_DATABASE = "database"
CONF_APP_NAME = "app_name"
CONF_QUEUE_SIZE = "queue_size"
CONF_QUERY = "query"

sql_server_ns = cg.esphome_ns.namespace("sql_server")
SQLServerComponent = sql_server_ns.class_("SQLServerComponent", cg.Component)
ExecuteAction = sql_server_ns.class_("ExecuteAction", automation.Action)
IsConnectedCondition = sql_server_ns.class_("IsConnectedCondition", automation.Condition)
SQLResult = sql_server_ns.class_("SQLResult")

CONF_SQL_SERVER_ID = "sql_server_id"
CONF_COLUMN = "column"
CONF_MAX_TEXT_SIZE = "max_text_size"
CONF_TLS = "tls"
CONF_CA_CERTIFICATE = "ca_certificate"
CONF_USE_CERTIFICATE_BUNDLE = "use_certificate_bundle"
CONF_SERVER_NAME = "server_name"
CONF_ON_RESULT = "on_result"
CONF_ON_ERROR = "on_error"
CONF_CONNECT_TIMEOUT = "connect_timeout"
CONF_RESPONSE_TIMEOUT = "response_timeout"
CONF_RETRY = "retry"
CONF_WAIT_FOR_CONNECTION = "wait_for_connection"


def polling_query_schema(default_interval: str):
    """What the sensor, text_sensor and binary_sensor platforms share"""
    return cv.Schema(
        {
            cv.GenerateID(CONF_SQL_SERVER_ID): cv.use_id(SQLServerComponent),
            cv.Required(CONF_QUERY): cv.string,
            cv.Optional(CONF_COLUMN, default=0): cv.int_range(min=0, max=1023),
        }
    ).extend(cv.polling_component_schema(default_interval))


async def setup_polling_query(var, config):
    await cg.register_component(var, config)
    parent = await cg.get_variable(config[CONF_SQL_SERVER_ID])
    cg.add(var.set_parent(parent))
    cg.add(var.set_query(config[CONF_QUERY]))
    cg.add(var.set_column(config[CONF_COLUMN]))


def _tdslite_root() -> Path:
    """The tdslite repository: this component lives in its
    extras/esphome/components/, and builds against that copy's headers."""
    root = Path(__file__).resolve().parents[4]
    if not (root / "src" / "tdslite.h").is_file():
        raise cv.Invalid(
            f"tdslite's headers are not at {root / 'src'}. Load this component "
            "from the tdslite repository, with path: extras/esphome/components"
        )
    return root


def _validate_tdslite(config):
    _tdslite_root()
    return config


# Kept out of `esphome config` output. Older ESPHome versions, without
# cv.sensitive, hid fields named like passwords anyway.
_sensitive = getattr(cv, "sensitive", lambda validator: validator)


def _validate_pem(value):
    value = cv.string_strict(value)
    if "-----BEGIN CERTIFICATE-----" not in value:
        raise cv.Invalid("Expected PEM text: -----BEGIN CERTIFICATE----- ...")
    return value


# TDS 8.0 strict mode, with esp-tls. The server's certificate is always
# verified: against ca_certificate, or ESP-IDF's certificate bundle.
TLS_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.Exclusive(CONF_CA_CERTIFICATE, "trust"): _validate_pem,
            cv.Exclusive(CONF_USE_CERTIFICATE_BUNDLE, "trust"): cv.boolean,
            cv.Optional(CONF_SERVER_NAME): cv.string_strict,
        }
    ),
    cv.has_exactly_one_key(CONF_CA_CERTIFICATE, CONF_USE_CERTIFICATE_BUNDLE),
)


def _validate_tls_platform(config):
    if CONF_TLS in config and not CORE.is_esp32:
        raise cv.Invalid("tls is only available on ESP32", [CONF_TLS])
    tls = config.get(CONF_TLS, {})
    if tls.get(CONF_USE_CERTIFICATE_BUNDLE) is False:
        raise cv.Invalid(
            "Set ca_certificate, or use_certificate_bundle: true",
            [CONF_TLS, CONF_USE_CERTIFICATE_BUNDLE],
        )
    return config


def _final_validate_clock(config):
    # With tls, the server certificate's validity dates are checked, which
    # needs the device's clock: a time component must set it
    entries = config if isinstance(config, list) else [config]
    if any(CONF_TLS in c for c in entries) and "time" not in fv.full_config.get():
        raise cv.Invalid(
            "tls checks the server certificate's validity dates, against the "
            "device's clock: add a time component to set it, e.g.\n"
            "time:\n  - platform: sntp",
            [CONF_TLS],
        )
    return config


FINAL_VALIDATE_SCHEMA = _final_validate_clock


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(SQLServerComponent),
            cv.Required(CONF_HOST): cv.string_strict,
            cv.Optional(CONF_PORT, default=1433): cv.port,
            cv.Optional(CONF_DATABASE, default=""): cv.string,
            cv.Required(CONF_USERNAME): cv.string_strict,
            cv.Required(CONF_PASSWORD): _sensitive(cv.string),
            cv.Optional(CONF_APP_NAME, default="esphome"): cv.string,
            cv.Optional(CONF_QUEUE_SIZE, default=16): cv.int_range(min=1, max=256),
            cv.Optional(CONF_MAX_TEXT_SIZE, default=255): cv.int_range(min=1, max=4000),
            cv.Optional(CONF_CONNECT_TIMEOUT, default="5s"): cv.All(
                cv.positive_time_period_milliseconds,
                cv.Range(min=cv.TimePeriod(milliseconds=100)),
            ),
            # Each read waits up to this long: set it above the time your
            # slowest query takes
            cv.Optional(CONF_RESPONSE_TIMEOUT, default="10s"): cv.All(
                cv.positive_time_period_milliseconds,
                cv.Range(min=cv.TimePeriod(milliseconds=100)),
            ),
            cv.Optional(CONF_TLS): TLS_SCHEMA,
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on([PLATFORM_ESP32, PLATFORM_HOST]),
    _validate_tdslite,
    _validate_tls_platform,
)


async def to_code(config):
    root = _tdslite_root()
    if CORE.is_esp32:
        from esphome.components import esp32

        # The repository root is an ESP-IDF component (its CMakeLists.txt
        # and idf_component.yml); native ESP-IDF builds ignore -I flags.
        # It requires esp-tls, which ESPHome leaves out unless asked.
        esp32.add_idf_component(name="tdslite", path=root.as_posix())
        esp32.request_tls()
        if CONF_TLS in config:
            # Check the validity dates of the server's certificate (off in
            # ESP-IDF's defaults). The worker waits for the clock to be set.
            esp32.add_idf_sdkconfig_option("CONFIG_MBEDTLS_HAVE_TIME_DATE", True)
    else:
        cg.add_build_flag(f"-I{(root / 'src').as_posix()}")

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_host(config[CONF_HOST]))
    cg.add(var.set_port(config[CONF_PORT]))
    cg.add(var.set_database(config[CONF_DATABASE]))
    cg.add(var.set_username(config[CONF_USERNAME]))
    cg.add(var.set_password(config[CONF_PASSWORD]))
    cg.add(var.set_app_name(config[CONF_APP_NAME]))
    cg.add(var.set_queue_size(config[CONF_QUEUE_SIZE]))
    cg.add(var.set_max_text_size(config[CONF_MAX_TEXT_SIZE]))
    cg.add(var.set_connect_timeout(config[CONF_CONNECT_TIMEOUT].total_milliseconds))
    cg.add(var.set_response_timeout(config[CONF_RESPONSE_TIMEOUT].total_milliseconds))

    if tls := config.get(CONF_TLS):
        from esphome.components import esp32

        cg.add_define("USE_SQL_SERVER_TLS")
        if CONF_CA_CERTIFICATE in tls:
            cg.add(var.set_tls_ca_certificate(tls[CONF_CA_CERTIFICATE]))
        else:
            esp32.require_certificate_bundle()
            cg.add(var.set_tls_use_certificate_bundle(True))
        if CONF_SERVER_NAME in tls:
            cg.add(var.set_tls_server_name(tls[CONF_SERVER_NAME]))


def _parameter(value):
    """A query parameter: a lambda, or a constant string, number or boolean.
    The C++ type of the value picks the SQL type: float -> REAL, double
    (and constant numbers with a decimal point) -> FLOAT, integers ->
    BIGINT, bool -> BIT, strings -> NVARCHAR."""
    if isinstance(value, Lambda):
        return value
    if isinstance(value, float) and not math.isfinite(value):
        raise cv.Invalid("SQL Server can't store NaN or infinity")
    if (
        isinstance(value, int)
        and not isinstance(value, bool)
        and not -(2**63) <= value < 2**63
    ):
        raise cv.Invalid("An integer parameter must fit in a BIGINT (64 bits)")
    if isinstance(value, (bool, int, float, str)):
        return value
    raise cv.Invalid(
        "A parameter must be a !lambda, or a constant string, number or boolean"
    )


EXECUTE_ACTION_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.use_id(SQLServerComponent),
        cv.Required(CONF_QUERY): cv.templatable(cv.string),
        cv.Optional(CONF_PARAMETERS, default=[]): cv.ensure_list(_parameter),
        cv.Optional(CONF_ON_RESULT): automation.validate_automation(single=True),
        cv.Optional(CONF_ON_ERROR): automation.validate_automation(single=True),
        # Send it again when the connection is lost after sending? Then
        # the server may run it twice: only for requests that can.
        cv.Optional(CONF_RETRY, default=False): cv.boolean,
        # While the server is unreachable, wait (true), or fail at once
        cv.Optional(CONF_WAIT_FOR_CONNECTION, default=True): cv.boolean,
    }
)


def _rename_outer_results(args):
    """Renames the arguments named result (of an enclosing sql_server.execute)
    to outer_result, outer_result2, ...: a trigger's arguments need unique
    names, and result is the new one's."""
    used = {name for _, name in args}
    renamed = []
    for type_, name in args:
        if name == "result":
            new, i = "outer_result", 2
            while new in used:
                new, i = f"outer_result{i}", i + 1
            used.add(new)
            name = new
        renamed.append((type_, name))
    return renamed


# Not synchronous: on_result and on_error run later, with copies of the
# trigger's arguments, so they must own their strings (no StringRef)
@automation.register_action(
    "sql_server.execute", ExecuteAction, EXECUTE_ACTION_SCHEMA, synchronous=False
)
async def execute_action_to_code(config, action_id, template_arg, args):
    parent = await cg.get_variable(config[CONF_ID])
    var = cg.new_Pvariable(action_id, template_arg, parent)
    query = await cg.templatable(config[CONF_QUERY], args, cg.std_string)
    cg.add(var.set_query(query))

    value_t = "esphome::sql_server::sql_value"
    for p in config[CONF_PARAMETERS]:
        if isinstance(p, Lambda):
            lambda_ = await cg.process_lambda(p, args)
            cg.add(var.add_param(lambda_))
        elif isinstance(p, bool):
            cg.add(var.add_constant(cg.RawExpression(f"{value_t}::boolean({str(p).lower()})")))
        elif isinstance(p, int):
            # -2**63 has no literal of its own in C++
            literal = f"{p}LL" if p != -(2**63) else f"({p + 1}LL - 1)"
            cg.add(var.add_constant(cg.RawExpression(f"{value_t}::integer({literal})")))
        elif isinstance(p, float):
            cg.add(var.add_constant(cg.RawExpression(f"{value_t}::real8({p!r})")))
        else:
            cg.add(
                var.add_constant(
                    cg.RawExpression(f"{value_t}::text({cpp_string_escape(p)})")
                )
            )

    # The triggers see the result, and the action's own arguments (e.g. x).
    # In a nested sql_server.execute, the enclosing one's result is still
    # there, as outer_result.
    trigger_args = [(SQLResult, "result"), *_rename_outer_results(args)]
    if result_conf := config.get(CONF_ON_RESULT):
        await automation.build_automation(
            var.get_result_trigger(), trigger_args, result_conf
        )
    if error_conf := config.get(CONF_ON_ERROR):
        await automation.build_automation(
            var.get_error_trigger(), trigger_args, error_conf
        )
    if CONF_ON_RESULT in config or CONF_ON_ERROR in config:
        cg.add(var.set_wants_result(True))
    if config[CONF_RETRY]:
        cg.add(var.set_retry(True))
    if not config[CONF_WAIT_FOR_CONNECTION]:
        cg.add(var.set_wait_for_connection(False))
    return var


@automation.register_condition(
    "sql_server.is_connected",
    IsConnectedCondition,
    cv.Schema({cv.GenerateID(): cv.use_id(SQLServerComponent)}),
)
async def is_connected_to_code(config, condition_id, template_arg, args):
    parent = await cg.get_variable(config[CONF_ID])
    return cg.new_Pvariable(condition_id, template_arg, parent)
