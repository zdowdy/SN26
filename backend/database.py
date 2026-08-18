from sqlmodel import Session, SQLModel, create_engine

DATABASE_URL = "sqlite:///./security_node.db"

# SQLite only allows a connection to be used by the thread that created it by
# default; FastAPI can hand a request to a different worker thread, so this
# is disabled and SQLAlchemy's pooling is trusted to keep access serialized.
engine = create_engine(DATABASE_URL, connect_args={"check_same_thread": False})


def create_db_and_tables() -> None:
    SQLModel.metadata.create_all(engine)


def get_session():
    with Session(engine) as session:
        yield session
